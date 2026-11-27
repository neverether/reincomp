package service

import (
	"context"
	"testing"

	pb "lunar-tear/server/gen/proto"
	"lunar-tear/server/internal/store"

	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
)

func TestCostumeSkillPurchase(t *testing.T) {
	holder := loadMaster(t)
	const costume = "guardian-exile"
	const refiningAgent int32 = 301009
	gold := holder.Get().GameConfig.ConsumableItemIdForGold
	for _, test := range []struct {
		name                             string
		agents, coins, levels            int32
		wantAgents, wantCoins, wantLevel int32
		wantCode                         codes.Code
	}{
		{"one level", 4, 500, 1, 1, 300, 2, codes.OK},
		{"two levels", 7, 500, 2, 0, 0, 3, codes.OK},
		{"missing the last material", 6, 500, 2, 6, 500, 1, codes.FailedPrecondition},
		{"missing the last gold", 7, 499, 2, 7, 499, 1, codes.FailedPrecondition},
	} {
		t.Run(test.name, func(t *testing.T) {
			users := newMemUsers()
			u := &users.user
			u.Costumes[costume] = store.CostumeState{UserCostumeUuid: costume, CostumeId: 21003, Level: 60}
			u.CostumeActiveSkills[costume] = store.CostumeActiveSkillState{UserCostumeUuid: costume, Level: 1}
			u.Materials[refiningAgent] = test.agents
			u.ConsumableItems[gold] = test.coins
			s := NewCostumeServiceServer(users, users, holder)
			_, err := s.EnhanceActiveSkill(context.Background(), &pb.EnhanceActiveSkillRequest{UserCostumeUuid: costume, AddLevelCount: test.levels})
			if code := status.Code(err); code != test.wantCode {
				t.Errorf("status %v, want %v", code, test.wantCode)
			}
			if m, g, l := u.Materials[refiningAgent], u.ConsumableItems[gold], u.CostumeActiveSkills[costume].Level; m != test.wantAgents || g != test.wantCoins || l != test.wantLevel {
				t.Errorf("saved %d materials, %d gold and level %d, want %d, %d, %d", m, g, l, test.wantAgents, test.wantCoins, test.wantLevel)
			}
		})
	}
}
