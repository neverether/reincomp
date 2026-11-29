"""Run with the packaged Pod Programs Python and REINCOMP_TEST_MASTER pointing to the Global master."""
import os
import unittest


@unittest.skipUnless(os.environ.get("REINCOMP_TEST_MASTER"), "requires the Global game master")
class FixedStoryEnemiesTest(unittest.TestCase):
    def test_chapter_three_with_hard_enemies(self):
        from android_calendar import read_master
        from android_challenges import hard_enemies, records

        toc, blob = read_master(os.environ["REINCOMP_TEST_MASTER"])
        changed = {}
        hard_enemies(toc, blob, changed, 5)

        def levels(changes):
            return {(row["BattleNpcId"], row["BattleNpcCostumeUuid"]): row["Level"]
                    for row in records(toc, blob, changes, "m_battle_npc_costume")}

        before, after = levels({}), levels(changed)
        # The same beetle costume appears in several decks. Only the enemy
        # instance from Normal 3-1, where the game supplies Dimos, is exempt.
        self.assertEqual(after[1, "83"], before[1, "83"])
        for quest, enemy in (("Normal 3-2", "84"), ("Hard 3-1", "104"), ("Very Hard 3-1", "2283")):
            with self.subTest(quest=quest):
                self.assertEqual(after[1, enemy], 5 * before[1, enemy])


if __name__ == "__main__":
    unittest.main()
