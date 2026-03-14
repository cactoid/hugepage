# hugepage_migrate — HugePage NUMA Migration Driver

Sysfs 経由で HugePage (hugetlb / THP) を指定した NUMA ノードへ
マイグレーションするカーネルドライバです。

---

## ファイル構成

```
hugepage_migrate/
├── hugepage_migrate.c   # ドライバ本体
├── Makefile
└── README.md
```

---

## 動作環境

| 項目 | 要件 |
|------|------|
| カーネル | 5.15 以降推奨 (migrate_pages API) |
| アーキテクチャ | x86_64 / arm64 |
| カーネル設定 | `CONFIG_HUGETLB_PAGE=y`, `CONFIG_MIGRATION=y`, `CONFIG_NUMA=y` |

---

## ビルド & ロード

```bash
# ビルド
make

# ロード
sudo insmod hugepage_migrate.ko

# sysfs エントリ確認
ls /sys/kernel/hugepage_migrate/
# phys_addr  target_node  migrate  result
```

---

## 使い方

### 1. 物理アドレスを設定

```bash
echo 0x200000000 > /sys/kernel/hugepage_migrate/phys_addr
```

- hugepage の**先頭**物理アドレスを 16 進 (0x...) または 10 進で指定
- PAGE_ALIGN されている必要あり

### 2. マイグレーション先の NUMA ノードを設定

```bash
echo 1 > /sys/kernel/hugepage_migrate/target_node
```

### 3. マイグレーション実行

```bash
echo 1 > /sys/kernel/hugepage_migrate/migrate
```

### 4. 結果確認

```bash
cat /sys/kernel/hugepage_migrate/result
# ok: migrated pfn=0x200000 to node 1
```

---

## sysfs 属性一覧

| 属性 | アクセス | 説明 |
|------|----------|------|
| `phys_addr` | rw | 対象 hugepage の物理アドレス |
| `target_node` | rw | マイグレーション先 NUMA ノード番号 |
| `migrate` | w | `1` を書き込むとマイグレーション実行 |
| `result` | r | 直前の実行結果メッセージ |

---

## Makefile ターゲット

```bash
make                        # ビルド
make clean                  # クリーン
make load                   # insmod
make unload                 # rmmod
make reload                 # rmmod + insmod
make install                # modules_install + depmod
make test PHYS_ADDR=0x200000000 TARGET_NODE=1  # smoke test
```

---

## 動作フロー

```
sysfs write "migrate"
        │
        ▼
  phys_addr → pfn_to_page()
        │
        ▼
  PageHuge or PageTransHuge チェック
        │
        ▼
  isolate_lru_page()        ← LRU から一時切り離し
        │
        ▼
  migrate_pages()           ← alloc_migration_target で target node に確保
        │
        ├─ 成功 → put_page()
        └─ 失敗 → putback_movable_pages()
```

---

## 注意事項

1. **pinned ページは移動不可** — DMA マップ中や `mlock` されたページは
   `isolate_lru_page` が失敗します。
2. **物理アドレスは hugepage の先頭** — compound page の途中 pfn を
   指定すると `compound_head()` で先頭に補正されます。
3. **root 権限が必要** — sysfs 書き込みは root (または CAP_SYS_ADMIN) が必要です。
4. **カーネル API の変化** — `migrate_pages()` のシグネチャは
   カーネルバージョンによって異なります。5.15 / 6.1 / 6.6 LTS で動作確認を推奨します。

---

## アンロード

```bash
sudo rmmod hugepage_migrate
```
