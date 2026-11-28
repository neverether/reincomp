package sqlite

import (
	"database/sql"
	"maps"

	"lunar-tear/server/internal/store"
)

// A settings-only write can retain the other collections in the cached save.
// First check that the writer and reader see the same database snapshot.
func (s *SQLiteStore) beforeSaleSettingsWrite(tx *sql.Tx, uid int64, before map[int32]store.AutoSaleSettingState) *collectionSnapshot {
	cached := s.collections.Load()
	if cached == nil || !maps.Equal(cached.user.AutoSaleSettings, before) {
		return nil
	}
	version, ok := readCollectionVersion(tx, uid)
	if !ok || cached.version != version {
		return nil
	}
	return cached
}

func saleSettingsSnapshot(tx *sql.Tx, base *collectionSnapshot, after map[int32]store.AutoSaleSettingState) *collectionSnapshot {
	if base == nil {
		return nil
	}
	// Each insert, update or delete of a setting affects exactly one row.
	// Any other write, including a daily mission update, invalidates the cache.
	expected := base.version
	before := base.user.AutoSaleSettings
	for key, value := range after {
		if old, ok := before[key]; !ok || old != value {
			expected.local++
		}
	}
	for key := range before {
		if _, ok := after[key]; !ok {
			expected.local++
		}
	}
	version, ok := readCollectionVersion(tx, expected.userID)
	if !ok || version != expected {
		return nil
	}
	// A custom trigger could substitute a change in another table for a
	// requested setting. Fall back to reading the full save in that case.
	const triggers = `SELECT EXISTS (
		SELECT 1 FROM main.sqlite_schema WHERE type='trigger' AND tbl_name='user_auto_sale_settings' COLLATE NOCASE
		UNION ALL
		SELECT 1 FROM temp.sqlite_schema WHERE type='trigger' AND tbl_name='user_auto_sale_settings' COLLATE NOCASE
	)`
	var hasTrigger bool
	if err := tx.QueryRow(triggers).Scan(&hasTrigger); err != nil || hasTrigger {
		return nil
	}
	rows, err := tx.Query(`SELECT possession_auto_sale_item_type, possession_auto_sale_item_value
		FROM user_auto_sale_settings WHERE user_id=?`, expected.userID)
	if err != nil {
		return nil
	}
	defer rows.Close()
	saved := make(map[int32]store.AutoSaleSettingState, len(after))
	for rows.Next() {
		var setting store.AutoSaleSettingState
		if err := rows.Scan(&setting.PossessionAutoSaleItemType, &setting.PossessionAutoSaleItemValue); err != nil {
			return nil
		}
		saved[setting.PossessionAutoSaleItemType] = setting
	}
	if rows.Err() != nil || !maps.Equal(saved, after) {
		return nil
	}
	updated := *base
	updated.version = version
	updated.user.AutoSaleSettings = saved
	return &updated
}
