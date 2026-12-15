DBF 1.x import test (test data only: disable or delete after testing)

Enable this mod in MO2 below DynamicBookFramework, start the game, load a save.
Get the books (console):  player.additem 1AFC0 1  (A Dance in Fire, v1)
                          player.additem 1ACEF 1  (The Lusty Argonian Maid, v1)
                          player.additem 1ACC7 1  (Beggar Prince)
Settings (SKSE menu) > Dynamic Book Framework > Books from 1.x > Look again.
Expect: 4 books found; 5 saves (none marked "this character": AAAA1111 / BBBB2222 are made up).

1. Pick Save3_AAAA1111..., Replace OFF, Import.
   A Dance in Fire, v1: the old journal text, a bookmark "Bookmark 1" before "i just woke up",
     CHAIN-1 (bold / italic shown), CHAIN-2 with "Bookmark 2" just before it, CHAIN-3.
     No BRANCH line, no OTHER CHARACTER line.
   The Lusty Argonian Maid, v1: "...rewritten in 1.x." and MAID line.
   Beggar Prince: skipped (already written in) if you wrote in it with 2.0, else imported.
   No Such Book In This Game: skipped (no book with that name).
2. Pick Save4_AAAA1111..., Replace ON, Import.
   A Dance in Fire, v1 now: journal, CHAIN-1, BRANCH. No CHAIN-2 / CHAIN-3.
   The Lusty Argonian Maid, v1: no MAID line (Save2 is not in Save4's history).
   Beggar Prince: replaced by the 1.x line (your 2.0 text there is overwritten!).
3. Save, reload: the imported texts and bookmarks are still there.
