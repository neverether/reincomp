package questflow

import (
	"testing"

	"lunar-tear/server/internal/model"
	"lunar-tear/server/internal/store"
)

func TestMemoirSaleMenuDrops(t *testing.T) {
	// The quest confirmation screen sends rarity codes and zero-based Sub No. choices.
	settings := func(rarity, sub string) map[int32]store.AutoSaleSettingState {
		return map[int32]store.AutoSaleSettingState{
			1: {PossessionAutoSaleItemType: 1, PossessionAutoSaleItemValue: rarity},
			2: {PossessionAutoSaleItemType: 2, PossessionAutoSaleItemValue: sub},
		}
	}
	for _, tc := range []struct {
		name    string
		choices map[int32]store.AutoSaleSettingState
		sold    []int32
	}{
		{"off", nil, nil},
		{"one", settings("10", "0"), []int32{101}},
		{"two and four", settings("20,40", "1,3"), []int32{202, 204, 402, 404}},
		{"five", settings("40", "4"), []int32{405}},
		{"all", settings("10,20,30,40", "0,1,2,3,4"), []int32{101, 102, 103, 104, 105, 201, 202, 203, 204, 205, 301, 302, 303, 304, 305, 401, 402, 403, 404, 405}},
		{"no rarity", settings("", "0,1,2,3,4"), nil},
		{"no sub number", settings("10,20,30,40", ""), nil},
		{"out of range", settings("10", "-1,5,11,2147483648,2x"), nil},
		{"unrecognized setting", map[int32]store.AutoSaleSettingState{
			1: {PossessionAutoSaleItemValue: "20"},
			9: {PossessionAutoSaleItemValue: "1,3"},
		}, nil},
	} {
		t.Run(tc.name, func(t *testing.T) {
			g := &store.PossessionGranter{
				PartsById:                map[int32]store.PartsRef{},
				GoldConsumableItemId:     1,
				PartsSellPriceL1ByRarity: map[int32]int32{10: 50, 20: 100, 30: 150, 40: 200},
			}
			h := &QuestHandler{Granter: g}
			user := store.SeedUserState(1, "u", 0, model.DefaultPlatform)
			var drops []RewardGrant
			for rarity := int32(10); rarity <= 40; rarity += 10 {
				for rank := int32(1); rank <= 5; rank++ {
					id := rarity*10 + rank
					g.PartsById[id] = store.PartsRef{RarityType: rarity, PartsInitialLotteryId: rank}
					drops = append(drops, RewardGrant{PossessionType: model.PossessionTypeParts, PossessionId: id, Count: 1})
				}
			}
			raritySet, rankSet := parseAutoSaleRules(tc.choices)
			goldBefore := user.ConsumableItems[1]
			h.grantDropRewards(user, drops, raritySet, rankSet, 1)
			expectedSales := map[int32]bool{}
			var gold int32
			for _, id := range tc.sold {
				expectedSales[id] = true
				gold += g.PartsSellPriceL1ByRarity[g.PartsById[id].RarityType]
			}
			kept := map[int32]int{}
			for _, part := range user.Parts {
				kept[part.PartsId]++
			}
			for _, d := range drops {
				id := d.PossessionId
				if expectedSales[id] {
					if !d.IsAutoSale || kept[id] != 0 {
						t.Errorf("memoir %d: sold=%t, in inventory=%d; want sold", id, d.IsAutoSale, kept[id])
					}
				} else if d.IsAutoSale || kept[id] != 1 {
					t.Errorf("memoir %d: sold=%t, in inventory=%d; want one kept", id, d.IsAutoSale, kept[id])
				}
			}
			if got := user.ConsumableItems[1] - goldBefore; got != gold {
				t.Errorf("gold delta %d, want %d", got, gold)
			}
		})
	}
}
