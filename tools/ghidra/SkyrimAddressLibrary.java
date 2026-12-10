// Labels a SkyrimSE.exe Ghidra database with Address Library IDs and CommonLibSSE-NG names.
//
// 1. Import SkyrimSE.exe (1.5.97, 1.6.x or 1.7.x) and let auto-analysis finish.
// 2. Run this script (Script Manager -> "Skyrim" category).
// 3. Pick the matching Address Library file from <Skyrim>/Data/SKSE/Plugins:
//      version-1-5-97-0.bin (SE)  |  versionlib-1-6-1170-0.bin / versionlib-1-7-104-0.bin (AE)
//
// What you get:
//   * Functions/objects CommonLib knows are named, e.g. Actor::GetLevel, RTTI_Actor, VTABLE_Actor
//     and get a plate comment "AddrLib SE 36344 / AE 37334" -> paste straight into RELOCATION_ID().
//   * Optional: every other function entry point that has an Address Library ID and still has a
//     default FUN_ name is renamed  id_<ID>  so Claude (via GhidraMCP) can always tell you the ID.
//
// Data file: commonlib_ids.csv next to this script (regenerate with tools/scrape_ids.py).
//@category Skyrim
//@menupath Tools.Skyrim.Apply Address Library

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

import ghidra.app.script.GhidraScript;
import ghidra.app.util.NamespaceUtils;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.Namespace;
import ghidra.program.model.symbol.SourceType;
import ghidra.program.model.symbol.Symbol;
import ghidra.program.model.symbol.SymbolTable;

public class SkyrimAddressLibrary extends GhidraScript {

	/** Address Library parser (formats 1, 2 and 5). Ported from CommonLibSSE-NG REL::IDDB. */
	public static class AddrLib {
		public int format;
		public String version = "?";
		public final Map<Long, Long> id2off = new HashMap<>();

		public boolean isAE() {
			return format != 1;
		}

		public static AddrLib load(byte[] data) {
			AddrLib lib = new AddrLib();
			ByteBuffer b = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
			lib.format = b.getInt();
			if (lib.format == 1 || lib.format == 2) {
				int[] v = { b.getInt(), b.getInt(), b.getInt(), b.getInt() };
				lib.version = v[0] + "." + v[1] + "." + v[2] + "." + v[3];
				int nameLen = b.getInt();
				b.position(b.position() + nameLen);
				long ptrSize = b.getInt();
				int count = b.getInt();
				long prevId = 0, prevOff = 0;
				for (int n = 0; n < count; n++) {
					int t = b.get() & 0xFF;
					int lo = t & 0xF, hi = t >> 4;
					long id;
					switch (lo) {
						case 0: id = b.getLong(); break;
						case 1: id = prevId + 1; break;
						case 2: id = prevId + (b.get() & 0xFF); break;
						case 3: id = prevId - (b.get() & 0xFF); break;
						case 4: id = prevId + (b.getShort() & 0xFFFF); break;
						case 5: id = prevId - (b.getShort() & 0xFFFF); break;
						case 6: id = b.getShort() & 0xFFFF; break;
						case 7: id = b.getInt() & 0xFFFFFFFFL; break;
						default: throw new IllegalStateException("corrupt id stream");
					}
					long tmp = (hi & 8) != 0 ? prevOff / ptrSize : prevOff;
					long off;
					switch (hi & 7) {
						case 0: off = b.getLong(); break;
						case 1: off = tmp + 1; break;
						case 2: off = tmp + (b.get() & 0xFF); break;
						case 3: off = tmp - (b.get() & 0xFF); break;
						case 4: off = tmp + (b.getShort() & 0xFFFF); break;
						case 5: off = tmp - (b.getShort() & 0xFFFF); break;
						case 6: off = b.getShort() & 0xFFFF; break;
						default: off = b.getInt() & 0xFFFFFFFFL; break;
					}
					if ((hi & 8) != 0) {
						off *= ptrSize;
					}
					lib.id2off.put(id, off);
					prevId = id;
					prevOff = off;
				}
			}
			else if (lib.format == 5) {
				long[] v = { b.getInt() & 0xFFFFFFFFL, b.getInt() & 0xFFFFFFFFL, b.getInt() & 0xFFFFFFFFL,
					b.getInt() & 0xFFFFFFFFL };
				lib.version = v[0] + "." + v[1] + "." + v[2] + "." + v[3];
				b.position(4 + 16 + 64);
				b.getInt(); // pointer size
				b.getInt(); // data format
				int count = b.getInt();
				for (int id = 0; id < count; id++) {
					long off = b.getInt() & 0xFFFFFFFFL;
					if (off != 0) {
						lib.id2off.put((long) id, off);
					}
				}
			}
			else {
				throw new IllegalArgumentException("Unsupported Address Library format " + lib.format);
			}
			return lib;
		}
	}

	private SymbolTable symbols;
	private int named, created, failed;

	@Override
	protected void run() throws Exception {
		symbols = currentProgram.getSymbolTable();

		File bin = askFile("Address Library for this exe (Data/SKSE/Plugins)", "Use this file");
		AddrLib lib = AddrLib.load(Files.readAllBytes(bin.toPath()));
		println(String.format("Address Library format %d, game %s, %d IDs (%s IDs)", lib.format,
			lib.version, lib.id2off.size(), lib.isAE() ? "AE" : "SE"));

		File csv = new File(getSourceFile().getParentFile().getFile(false), "commonlib_ids.csv");
		if (!csv.exists()) {
			csv = askFile("commonlib_ids.csv", "Use this file");
		}
		boolean labelAll = askYesNo("Skyrim Address Library",
			"Also rename every other unnamed function that has an Address Library ID to id_<ID>?\n" +
				"(Recommended: lets Claude read the ID straight from the function name.)");

		Address base = currentProgram.getImageBase();
		List<String> lines = Files.readAllLines(csv.toPath());
		monitor.initialize(lines.size());
		monitor.setMessage("Applying CommonLib names");
		for (String line : lines.subList(1, lines.size())) {
			monitor.checkCancelled();
			monitor.incrementProgress(1);
			String[] f = line.split(",");
			if (f.length < 4) {
				continue;
			}
			String kind = f[0], name = f[1];
			long se = Long.parseLong(f[2].trim()), ae = Long.parseLong(f[3].trim());
			long id = lib.isAE() ? ae : se;
			Long off = id == 0 ? null : lib.id2off.get(id);
			if (off == null) {
				continue;
			}
			apply(base.add(off), kind, name, "AddrLib SE " + se + " / AE " + ae, kind.equals("func"));
		}

		if (labelAll) {
			monitor.initialize(lib.id2off.size());
			monitor.setMessage("Labelling remaining IDs");
			String tag = lib.isAE() ? "AE" : "SE";
			for (Map.Entry<Long, Long> e : lib.id2off.entrySet()) {
				monitor.checkCancelled();
				monitor.incrementProgress(1);
				Address a = base.add(e.getValue());
				Function fn = getFunctionAt(a);
				if (fn != null && fn.getSymbol().getSource() == SourceType.DEFAULT) {
					try {
						fn.setName("id_" + e.getKey(), SourceType.ANALYSIS);
						appendPlate(a, "AddrLib " + tag + " " + e.getKey());
						named++;
					}
					catch (Exception ex) {
						failed++;
					}
				}
			}
		}
		println(String.format("Done: %d named, %d functions created, %d failed.", named, created, failed));
	}

	private void apply(Address a, String kind, String fullName, String plate, boolean isFunc) {
		try {
			MemoryBlock blk = currentProgram.getMemory().getBlock(a);
			if (blk == null) {
				return;
			}
			String clean = fullName.replaceAll("[^A-Za-z0-9_:~<>]", "_");
			int sep = clean.lastIndexOf("::");
			String nsPath = sep > 0 ? clean.substring(0, sep) : null;
			String shortName = sep > 0 ? clean.substring(sep + 2) : clean;
			Namespace ns = nsPath == null ? currentProgram.getGlobalNamespace()
					: NamespaceUtils.createNamespaceHierarchy(nsPath, null, currentProgram,
						SourceType.IMPORTED);

			if (isFunc && blk.isExecute()) {
				Function fn = getFunctionAt(a);
				if (fn == null) {
					fn = createFunction(a, null);
					if (fn != null) {
						created++;
					}
				}
				if (fn != null) {
					if (fn.getSymbol().getSource() != SourceType.USER_DEFINED) {
						fn.getSymbol().setNameAndNamespace(shortName, ns, SourceType.IMPORTED);
					}
					appendPlate(a, plate);
					named++;
					return;
				}
			}
			Symbol s = symbols.createLabel(a, shortName, ns, SourceType.IMPORTED);
			s.setPrimary();
			appendPlate(a, plate);
			named++;
		}
		catch (Exception ex) {
			failed++;
		}
	}

	private void appendPlate(Address a, String text) {
		String old = getPlateComment(a);
		if (old == null || old.isEmpty()) {
			setPlateComment(a, text);
		}
		else if (!old.contains(text)) {
			setPlateComment(a, old + "\n" + text);
		}
	}
}
