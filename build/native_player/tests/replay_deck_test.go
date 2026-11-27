package questflow

import (
	"testing"

	"lunar-tear/server/internal/masterdata"
	"lunar-tear/server/internal/model"
	"lunar-tear/server/internal/store"
)

func TestReplayUsesSelectedDeckForRewards(t *testing.T) {
	for _, tc := range []struct {
		name       string
		previous   store.UserQuestState
		battleOnly bool
	}{
		{name: "first replay"},
		{name: "previous deck", previous: store.UserQuestState{UserDeckNumber: 7, ClearCount: 2}, battleOnly: true},
		{name: "leave battle-only mode", previous: store.UserQuestState{UserDeckNumber: 7, IsBattleOnly: true}},
	} {
		t.Run(tc.name, func(t *testing.T) {
			h := testHandler()
			h.QuestById[testQuest] = masterdata.EntityMQuest{QuestId: testQuest, IsCountedAsQuest: true, CostumeExp: 75}
			user := testUser()
			user.MainQuest.CurrentQuestFlowType = int32(model.QuestFlowTypeReplayFlow)
			user.Quests[testQuest] = tc.previous

			h.HandleQuestStartReplay(user, testQuest, tc.battleOnly, 1, 1000)
			start := user.Quests[testQuest]
			if start.UserDeckNumber != 1 || start.IsBattleOnly != tc.battleOnly {
				t.Errorf("replay started with deck %d, battle-only %t; want deck 1, battle-only %t", start.UserDeckNumber, start.IsBattleOnly, tc.battleOnly)
			}
			h.HandleQuestFinish(user, testQuest, false, false, 2000)
			if got := user.Costumes["c1"].Exp; got != 75 {
				t.Errorf("selected costume earned %d experience, want 75", got)
			}
			if got := user.Quests[testQuest].ClearCount; got != tc.previous.ClearCount+1 {
				t.Errorf("clear count = %d, want %d", got, tc.previous.ClearCount+1)
			}
		})
	}
}
