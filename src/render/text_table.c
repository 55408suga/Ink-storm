#include "text_table.h"

#include "text_layout.h"

#include <string.h>

typedef struct {
    const char *ja;
    const char *en;
} TextEntry;

static const TextEntry k_text_table[TEXT_COUNT] = {
    [TEXT_NONE] = {.ja = "", .en = ""},
    [TEXT_GAME_TITLE] = {.ja = "墨嵐", .en = "INKSTORM"},
    [TEXT_ACT1_TITLE] = {.ja = "第一幕　開けた和紙の社", .en = "Act 1: Open Washi Shrine"},
    [TEXT_ACT2_TITLE] = {.ja = "第二幕　鳥居と岩柱", .en = "Act 2: Torii and Rock Pillars"},
    [TEXT_ACT3_TITLE] = {.ja = "第三幕　嵐の霊峰", .en = "Act 3: Storm of the Spirit Peak"},
    [TEXT_ACT1_SHORT] = {.ja = "第一幕", .en = "Act 1"},
    [TEXT_ACT2_SHORT] = {.ja = "第二幕", .en = "Act 2"},
    [TEXT_ACT3_SHORT] = {.ja = "第三幕", .en = "Act 3"},
    [TEXT_ACT1_SUBTITLE] = {.ja = "開けた和紙の社", .en = "Open Washi Shrine"},
    [TEXT_ACT2_SUBTITLE] = {.ja = "鳥居と岩柱", .en = "Torii and Rock Pillars"},
    [TEXT_ACT3_SUBTITLE] = {.ja = "嵐の霊峰", .en = "Storm of the Spirit Peak"},
    [TEXT_ACT1_TRAIT] = {.ja = "基礎戦場・弾返しと炎風", .en = "Open Field - Deflect & Burn"},
    [TEXT_ACT2_TRAIT] = {.ja = "柱へ叩きつけ・雷連鎖", .en = "Pillar Slams & Storm Chains"},
    [TEXT_ACT3_TRAIT] = {.ja = "山風と霊柱・三元共鳴", .en = "Mountain Wind & Cataclysm"},
    [TEXT_ACT1_DESC] =
        {.ja = "障害物のない和紙戦場 — 筆の風で敵弾を撃ち返し、炎で連殺を狙え",
         .en = "Open washi arena - deflect enemy shots with wind and chain fire kills"},
    [TEXT_ACT2_DESC] =
        {.ja = "鳥居と岩柱が戦場を区切る — 敵を柱へ叩きつけ、雷球で連鎖を起こせ",
         .en = "Torii and rock pillars divide the field - slam foes and chain lightning"},
    [TEXT_ACT3_DESC] =
        {.ja = "山風が墨を押し流し霊柱が属性を宿す — 三元共鳴で龍脈を討て",
         .en = "Mountain gusts drive ink while spirit pillars ignite - unleash Cataclysm"},
    [TEXT_ENDLESS_ACT_PREFIX] = {.ja = "第", .en = "Act "},
    [TEXT_ENDLESS_ACT_SUFFIX] = {.ja = "幕", .en = "Act"},
    [TEXT_ENDLESS_LOOP_LABEL] = {.ja = "周回", .en = "Loop"},

    [TEXT_HUD_WAVE] = {.ja = "波", .en = "Wave"},
    [TEXT_HUD_BOSS] = {.ja = "主", .en = "Boss"},
    [TEXT_HUD_QUOTA] = {.ja = "祓", .en = "Kills"},
    [TEXT_HUD_SCORE] = {.ja = "点", .en = "Score"},
    [TEXT_HUD_INK] = {.ja = "墨", .en = "Ink"},
    [TEXT_HUD_CHAIN] = {.ja = "一筆連殺", .en = "Chain"},
    [TEXT_HUD_SHRINE] = {.ja = "社", .en = "Shrine"},
    [TEXT_HUD_REMAINING_UNIT] = {.ja = "体", .en = "LEFT"},
    [TEXT_HUD_WAVE_CLEAR_SHORT] = {.ja = "祓済", .en = "CLEAR"},
    [TEXT_HUD_LOOP_SHORT] = {.ja = "周", .en = "L"},

    [TEXT_ENEMY_ARCHER_NAME] = {.ja = "弓妖", .en = "Bow Yokai"},
    [TEXT_ENEMY_ARCHER_INTRO] = {.ja = "矢を風筆で逸らし撃ち返せ",
                                 .en = "Deflect arrows with brush wind"},
    [TEXT_ENEMY_LANTERN_FIRE_NAME] = {.ja = "提灯妖・炎", .en = "Fire Lantern"},
    [TEXT_ENEMY_LANTERN_FIRE_INTRO] = {.ja = "火球を墨の渦へ導き着火せよ",
                                       .en = "Pull fireballs into ink vortex"},
    [TEXT_ENEMY_UMBRELLA_NAME] = {.ja = "唐傘妖", .en = "Umbrella Yokai"},
    [TEXT_ENEMY_UMBRELLA_INTRO] = {.ja = "風斬りで壁や敵へ叩きつけよ",
                                   .en = "Slam into walls with Gale Burst"},
    [TEXT_ENEMY_BOSS_TENGU_NAME] = {.ja = "大天狗", .en = "O-Tengu"},
    [TEXT_ENEMY_BOSS_TENGU_INTRO] =
        {.ja = "紅風が止んだら弾を返し、天狗を大隙へ崩せ",
         .en = "When the gust fades, return its shots to break the Tengu"},
    [TEXT_ENEMY_LANTERN_STORM_NAME] = {.ja = "提灯妖・雷", .en = "Storm Lantern"},
    [TEXT_ENEMY_LANTERN_STORM_INTRO] = {.ja = "雷球を墨へ通し雷墨連鎖を起こせ",
                                        .en = "Guide storm orbs into ink for chain lightning"},
    [TEXT_ENEMY_KAMAITACHI_NAME] = {.ja = "鎌鼬", .en = "Kamaitachi"},
    [TEXT_ENEMY_KAMAITACHI_INTRO] = {.ja = "逆渦で流れを乱す俊足。偏向弾で仕留めよ",
                                     .en = "Disrupts vortices with gusts; strike swiftly"},
    [TEXT_ENEMY_STONE_ONI_NAME] = {.ja = "石鬼", .en = "Stone Oni"},
    [TEXT_ENEMY_STONE_ONI_INTRO] = {.ja = "踏み込み突進は風斬りで止め、柱へ叩きつけよ",
                                    .en = "Gale its stomp-charge to stop it; slam into pillars"},
    [TEXT_ENEMY_INK_LEECH_NAME] = {.ja = "墨吸い", .en = "Ink Leech"},
    [TEXT_ENEMY_INK_LEECH_INTRO] = {.ja = "墨を吸い膨らむ。炎上で焼き墨を奪い返せ",
                                    .en = "Absorbs ink to heal; burn it to burst ink back"},
    [TEXT_ENEMY_BOSS_NUE_NAME] = {.ja = "鵺", .en = "Nue"},
    [TEXT_ENEMY_BOSS_NUE_INTRO] = {.ja = "着地の輪が出たら風斬りで柱へ叩きつけよ",
                                   .en = "When Nue lands, Gale it into a pillar"},
    [TEXT_ENEMY_BOSS_RYU_NAME] = {.ja = "一筆龍", .en = "Ippitsu-Ryu"},
    [TEXT_ENEMY_BOSS_RYU_INTRO] = {.ja = "結界の龍玉を割り、点睛後は龍睛を射抜け",
                                   .en = "Break the warded orbs, then strike the awakened eye"},
    [TEXT_ENEMY_OFUDA_FOX_NAME] = {.ja = "狐符", .en = "Ofuda Fox"},
    [TEXT_ENEMY_OFUDA_FOX_INTRO] = {.ja = "味方に結界を張り、追尾符を放つ",
                                    .en = "Wards allies with barriers and fires homing ofuda"},
    [TEXT_ENEMY_BOSS_RYU_ORB_NAME] = {.ja = "龍玉", .en = "Dragon Orb"},
    [TEXT_ENEMY_BOSS_RYU_ORB_INTRO] = {.ja = "一筆龍が宿す属性の核",
                                       .en = "Elemental core borne by Ippitsu-Ryu"},
    [TEXT_ENEMY_SHADOW_DASHER_NAME] = {.ja = "影走り", .en = "Shadow Dasher"},
    [TEXT_ENEMY_SHADOW_DASHER_INTRO] = {.ja = "屈んだら突進の合図。風筆で弾き壁へ叩きつけよ",
                                        .en = "A crouch means a dash; flick it into a wall"},
    [TEXT_ENEMY_IRON_DIVER_NAME] = {.ja = "鉄鬼", .en = "Iron Diver"},
    [TEXT_ENEMY_IRON_DIVER_INTRO] =
        {.ja = "鉄鎧は風に動じぬ。着地輪へ炎雷を敷くか、跳躍を風斬りで破甲せよ",
         .en = "Iron armor resists wind; trap its landing with fire/storm or Gale to shatter"},
    [TEXT_BOSS_TENGU_EPITHET] = {.ja = "紅風の大天狗", .en = "O-Tengu of the Crimson Wind"},
    [TEXT_BOSS_NUE_EPITHET] = {.ja = "雷雲の鵺", .en = "Nue of the Thunderclouds"},
    [TEXT_BOSS_RYU_EPITHET] = {.ja = "霊峰の龍脈", .en = "Dragon Vein of the Spirit Peak"},
    [TEXT_BOSS_CUE_TENGU_P1] = {.ja = "紅風の後に矢が来る — 風が止んだら弾を返して崩せ",
                                .en =
                                    "Gust first, volley after - return shots to break its stance"},
    [TEXT_BOSS_CUE_TENGU_P2] =
        {.ja = "羽団扇の逆渦は渦印で打ち消し、返し弾で崩せ",
         .en = "Cancel the reverse fan vortex with Cyclone, keep returning shots"},
    [TEXT_BOSS_CUE_NUE_MOVING] =
        {.ja = "雷帯を墨で繋げば『雷縛り』（停止延長＋崩し） — 弾返しでも崩せる",
         .en = "Link thunder trails with ink to Thunder-Pin (+stagger), or return orbs"},
    [TEXT_BOSS_CUE_NUE_GROUNDED] =
        {.ja = "着地！ 風斬りで柱・壁へ叩きつけよ（大隙を狙え・連続時は大ダメ＋怯み）",
         .en = "Grounded! Gale Nue into a pillar or wall (BREAK, or stun on guard)"},
    [TEXT_BOSS_CUE_RYU_P1] =
        {.ja = "本体は結界で無敵 — 光る龍玉を割れ（爆風＋霊柱共鳴）",
         .en = "Head is warded - break glowing Dragon Orbs (blast + Spirit Pillar)"},
    [TEXT_BOSS_CUE_RYU_P2] = {.ja = "点睛：龍睛が弱点 — 偏向弾と三元共鳴で射抜け",
                              .en =
                                  "Eye awakened - hit the head with returned shots and Cataclysm"},
    [TEXT_BOSS_CUE_RYU_P3] =
        {.ja = "昇龍：渦印で龍巻きを押し返し、三元共鳴(×2)と返し弾で崩せ",
         .en = "Ascension: push back Coil with Cyclone - Cataclysm x2 & returns break"},
    [TEXT_BOSS_CUE_RYU_FLINCH] = {.ja = "怯み！ 残る龍玉を狙え（被ダメ×1.25）",
                                  .en = "FLINCH! Strike remaining orbs (x1.25 damage)"},
    [TEXT_BOSS_CUE_BREAK] = {.ja = "大隙＋墨昇華！ 今が攻め時（被ダメ×1.5・墨消費軽減）",
                             .en = "BREAK + Ink Surge! Strike now (x1.5 damage, lower ink cost)"},
    [TEXT_BOSS_CUE_VORTEX_CLASH] =
        {.ja = "逆渦展開中！ 近くに渦印（右クリック/E）を重ねて『風返し』せよ",
         .en = "Enemy Vortex! Cast Cyclone (RMB/E) nearby for a Gale Counter"},
    [TEXT_BOSS_CUE_TENGU_FEATHER] =
        {.ja = "紅羽の風核！ 墨の風筆・渦印・風斬りで天狗へ撃ち返せ",
         .en = "Crimson Feather! Hit with inked Wind, Cyclone, or Gale to fire back"},
    [TEXT_BOSS_CUE_RYU_LIGHTNING_ROD] =
        {.ja = "落雷予告！ 赤円に濃い墨を敷けば『避雷反撃』で雷を返せる",
         .en = "Lightning incoming! Paint dense ink on red rings to zap foes back"},

    [TEXT_CALLOUT_BLAZING] = {.ja = "紅蓮墨嵐！", .en = "Blazing Inkstorm!"},
    [TEXT_CALLOUT_TEMPEST] = {.ja = "雷墨連鎖", .en = "Tempest Lightning"},
    [TEXT_CALLOUT_THUNDERBURST] = {.ja = "爆雷！", .en = "Thunderburst!"},
    [TEXT_CALLOUT_CATACLYSM] = {.ja = "三元共鳴！", .en = "Cataclysm!"},
    [TEXT_CALLOUT_SLAM] = {.ja = "叩きつけ！", .en = "Slam!"},
    [TEXT_CALLOUT_CHAIN] = {.ja = "一筆連殺 ×", .en = "Chain x"},
    [TEXT_CALLOUT_SURGE] = {.ja = "墨昇華", .en = "Ink Surge"},
    [TEXT_CALLOUT_WAVE_CLEAR] = {.ja = "波を祓った", .en = "Wave Cleared"},
    [TEXT_CALLOUT_ACT_CLEAR] = {.ja = "幕を討った", .en = "Act Cleared"},
    [TEXT_CALLOUT_BOSS_BREAK] = {.ja = "大隙！", .en = "BREAK!"},

    [TEXT_REWARD_TITLE] = {.ja = "墨の恩恵を選べ", .en = "Choose a Blessing"},
    [TEXT_REWARD_RELIC_TITLE] = {.ja = "大遺物を選べ", .en = "Choose a Great Relic"},
    [TEXT_REWARD_FALLBACK_TITLE] = {.ja = "社を整えよ", .en = "Tend the Shrine"},
    [TEXT_REWARD_REROLL] = {.ja = "引き直し [R]", .en = "Reroll [R]"},
    [TEXT_REWARD_REPAIR] = {.ja = "社を修繕 +1 [4]", .en = "Repair Shrine +1 [4]"},
    [TEXT_REWARD_REPAIR_SHORT] = {.ja = "社を修繕", .en = "Repair Shrine"},
    [TEXT_REWARD_REPAIR_EXCESS] = {.ja = "超過分 +15 墨晶/HP", .en = "+15 Cr per excess HP"},
    [TEXT_REWARD_CRYSTAL_TITLE] = {.ja = "墨晶を得る", .en = "Claim Ink Crystals"},
    [TEXT_REWARD_LV] = {.ja = "Lv", .en = "Lv"},
    [TEXT_REWARD_HINT] = {.ja = "1〜3 またはクリックで選択", .en = "Press 1-3 or click to pick"},
    [TEXT_REWARD_FALLBACK_HINT] = {.ja = "1 / 2 またはクリックで選択",
                                   .en = "Press 1-2 or click to pick"},
    [TEXT_REWARD_TRADEOFF] = {.ja = "代償: ", .en = "Cost: "},

    [TEXT_AXIS_BLAZE] = {.ja = "紅蓮", .en = "Blaze"},
    [TEXT_AXIS_THUNDER] = {.ja = "雷霆", .en = "Thunder"},
    [TEXT_AXIS_GALE] = {.ja = "烈風", .en = "Gale"},
    [TEXT_AXIS_INKWAY] = {.ja = "墨道", .en = "Inkway"},
    [TEXT_AXIS_COMMON] = {.ja = "共通", .en = "Common"},

    /* 24 Upgrades */
    [TEXT_UPG_EMBER_TIP_NAME] = {.ja = "火種の筆", .en = "Ember Tip"},
    [TEXT_UPG_EMBER_TIP_LV1] = {.ja = "筆跡160pxごとに火種", .en = "Ember every 160px of stroke"},
    [TEXT_UPG_EMBER_TIP_LV2] = {.ja = "筆跡120pxごとに火種", .en = "Ember every 120px of stroke"},
    [TEXT_UPG_EMBER_TIP_LV3] = {.ja = "80pxごとに火種・量1.5倍",
                                .en = "Ember every 80px, 1.5x fire"},
    [TEXT_UPG_WILDFIRE_NAME] = {.ja = "延焼", .en = "Wildfire"},
    [TEXT_UPG_WILDFIRE_LV1] = {.ja = "燃焼量 ×1.25", .en = "Burn rate x1.25"},
    [TEXT_UPG_WILDFIRE_LV2] = {.ja = "燃焼量 ×1.5", .en = "Burn rate x1.50"},
    [TEXT_UPG_WILDFIRE_LV3] = {.ja = "燃焼量 ×1.8", .en = "Burn rate x1.80"},
    [TEXT_UPG_CHARGED_SEAL_NAME] = {.ja = "帯電印", .en = "Charged Seal"},
    [TEXT_UPG_CHARGED_SEAL_LV1] = {.ja = "渦に雷 0.45 が宿り続ける・待ち -10%",
                                   .en = "Cyclone holds 0.45 storm, CD -10%"},
    [TEXT_UPG_CHARGED_SEAL_LV2] = {.ja = "渦に雷 0.65 が宿り続ける・待ち -18%",
                                   .en = "Cyclone holds 0.65 storm, CD -18%"},
    [TEXT_UPG_CHARGED_SEAL_LV3] = {.ja = "渦に雷 0.85 が宿り続ける・待ち -25%",
                                   .en = "Cyclone holds 0.85 storm, CD -25%"},
    [TEXT_UPG_CHAIN_LIGHTNING_NAME] = {.ja = "連鎖雷", .en = "Chain Lightning"},
    [TEXT_UPG_CHAIN_LIGHTNING_LV1] = {.ja = "連鎖のホップ +1", .en = "Lightning hops +1"},
    [TEXT_UPG_CHAIN_LIGHTNING_LV2] = {.ja = "連鎖のホップ +2", .en = "Lightning hops +2"},
    [TEXT_UPG_CHAIN_LIGHTNING_LV3] = {.ja = "ホップ +3・距離 +30%", .en = "Hops +3, range +30%"},
    [TEXT_UPG_GREAT_VORTEX_NAME] = {.ja = "大渦", .en = "Great Vortex"},
    [TEXT_UPG_GREAT_VORTEX_LV1] = {.ja = "渦半径 +15%・持続 +0.2秒・待ち -15%",
                                   .en = "Vortex +15%, +0.2s, CD -15%"},
    [TEXT_UPG_GREAT_VORTEX_LV2] = {.ja = "渦半径 +30%・持続 +0.4秒・待ち -30%",
                                   .en = "Vortex +30%, +0.4s, CD -30%"},
    [TEXT_UPG_GREAT_VORTEX_LV3] = {.ja = "渦半径 +45%・持続 +0.6秒・待ち -45%",
                                   .en = "Vortex +45%, +0.6s, CD -45%"},
    [TEXT_UPG_SLAM_SHOCKWAVE_NAME] = {.ja = "叩きつけ衝撃", .en = "Slam Shockwave"},
    [TEXT_UPG_SLAM_SHOCKWAVE_LV1] = {.ja = "叩きつけ衝撃波 半径64・20",
                                     .en = "Slam wave rad 64, 20 dmg"},
    [TEXT_UPG_SLAM_SHOCKWAVE_LV2] = {.ja = "衝撃波 半径80・30", .en = "Slam wave rad 80, 30 dmg"},
    [TEXT_UPG_SLAM_SHOCKWAVE_LV3] = {.ja = "衝撃波 半径96・40・吹飛",
                                     .en = "Slam wave rad 96, 40 dmg + knock"},
    [TEXT_UPG_RICH_INK_NAME] = {.ja = "墨玉増量", .en = "Rich Ink"},
    [TEXT_UPG_RICH_INK_LV1] = {.ja = "33%で墨玉 +1", .en = "33% chance for +1 Ink Orb"},
    [TEXT_UPG_RICH_INK_LV2] = {.ja = "66%で墨玉 +1", .en = "66% chance for +1 Ink Orb"},
    [TEXT_UPG_RICH_INK_LV3] = {.ja = "100%で墨玉 +1", .en = "Always +1 Ink Orb"},
    [TEXT_UPG_LASTING_SURGE_NAME] = {.ja = "長き昇華", .en = "Lasting Surge"},
    [TEXT_UPG_LASTING_SURGE_LV1] = {.ja = "墨昇華 4.6秒", .en = "Ink Surge lasts 4.6s"},
    [TEXT_UPG_LASTING_SURGE_LV2] = {.ja = "墨昇華 5.6秒", .en = "Ink Surge lasts 5.6s"},
    [TEXT_UPG_LASTING_SURGE_LV3] = {.ja = "墨昇華 6.6秒", .en = "Ink Surge lasts 6.6s"},
    [TEXT_UPG_FLAME_GALE_NAME] = {.ja = "焔の風斬り", .en = "Flame Gale"},
    [TEXT_UPG_FLAME_GALE_LV1] = {.ja = "風斬りに炎 0.25", .en = "Gale adds 0.25 fire"},
    [TEXT_UPG_FLAME_GALE_LV2] = {.ja = "風斬りに炎 0.35", .en = "Gale adds 0.35 fire"},
    [TEXT_UPG_FLAME_GALE_LV3] = {.ja = "炎 0.5・終点で爆炎 20",
                                 .en = "Fire 0.50 + end blast 20 dmg"},
    [TEXT_UPG_INFERNO_NAME] = {.ja = "業火", .en = "Inferno"},
    [TEXT_UPG_INFERNO_LV1] = {.ja = "炎上ダメージ 14", .en = "Burn damage 14"},
    [TEXT_UPG_INFERNO_LV2] = {.ja = "炎上ダメージ 18", .en = "Burn damage 18"},
    [TEXT_UPG_INFERNO_LV3] = {.ja = "炎上 22・撃破時に火種", .en = "Burn 22 + ember on burn kill"},
    [TEXT_UPG_PHOENIX_ARROW_NAME] = {.ja = "不死鳥の矢", .en = "Phoenix Arrow"},
    [TEXT_UPG_PHOENIX_ARROW_LV1] = {.ja = "炎上弾の貫通 3", .en = "Burning shot pierce 3"},
    [TEXT_UPG_PHOENIX_ARROW_LV2] = {.ja = "炎上弾の貫通 4", .en = "Burning shot pierce 4"},
    [TEXT_UPG_PHOENIX_ARROW_LV3] = {.ja = "貫通 5・命中ごとに炎飛沫",
                                    .en = "Pierce 5 + fire splash on hit"},
    [TEXT_UPG_THUNDER_ARROW_NAME] = {.ja = "雷撃弾", .en = "Thunder Arrow"},
    [TEXT_UPG_THUNDER_ARROW_LV1] = {.ja = "雷撃弾の追加雷撃 2体",
                                    .en = "Storm shot arcs to 2 foes"},
    [TEXT_UPG_THUNDER_ARROW_LV2] = {.ja = "雷撃弾の追加雷撃 3体",
                                    .en = "Storm shot arcs to 3 foes"},
    [TEXT_UPG_THUNDER_ARROW_LV3] = {.ja = "3体・全偏向弾が自動帯電",
                                    .en = "3 arcs + all deflected shots charge"},
    [TEXT_UPG_SWIFT_THUNDER_NAME] = {.ja = "迅雷", .en = "Swift Thunder"},
    [TEXT_UPG_SWIFT_THUNDER_LV1] = {.ja = "雷撃の CD 0.45秒・雷が長く残る",
                                    .en = "Storm zap CD 0.45s, storm lingers"},
    [TEXT_UPG_SWIFT_THUNDER_LV2] = {.ja = "雷撃の CD 0.38秒・さらに残る",
                                    .en = "Storm zap CD 0.38s, lingers longer"},
    [TEXT_UPG_SWIFT_THUNDER_LV3] = {.ja = "雷撃の CD 0.30秒・最も長く残る",
                                    .en = "Storm zap CD 0.30s, lingers longest"},
    [TEXT_UPG_THUNDERBURST_FUSE_NAME] = {.ja = "爆雷の導火", .en = "Thunderburst Fuse"},
    [TEXT_UPG_THUNDERBURST_FUSE_LV1] = {.ja = "爆雷の閾値 0.26", .en = "Thunderburst thresh 0.26"},
    [TEXT_UPG_THUNDERBURST_FUSE_LV2] = {.ja = "爆雷の閾値 0.22", .en = "Thunderburst thresh 0.22"},
    [TEXT_UPG_THUNDERBURST_FUSE_LV3] = {.ja = "閾値 0.18・半径 +30%",
                                        .en = "Thresh 0.18 + radius +30%"},
    [TEXT_UPG_MIGHTY_STROKE_NAME] = {.ja = "剛腕の筆", .en = "Mighty Stroke"},
    [TEXT_UPG_MIGHTY_STROKE_LV1] = {.ja = "風筆の力 ×1.15", .en = "Brush force x1.15"},
    [TEXT_UPG_MIGHTY_STROKE_LV2] = {.ja = "風筆の力 ×1.30", .en = "Brush force x1.30"},
    [TEXT_UPG_MIGHTY_STROKE_LV3] = {.ja = "風筆の力 ×1.45", .en = "Brush force x1.45"},
    [TEXT_UPG_MAELSTROM_BIND_NAME] = {.ja = "渦縛り", .en = "Maelstrom Bind"},
    [TEXT_UPG_MAELSTROM_BIND_LV1] = {.ja = "渦で軽量敵を1.0秒拘束",
                                     .en = "Vortex binds light foes 1.0s"},
    [TEXT_UPG_MAELSTROM_BIND_LV2] = {.ja = "中量の敵も1.0秒拘束", .en = "Binds medium foes too"},
    [TEXT_UPG_MAELSTROM_BIND_LV3] = {.ja = "拘束中の敵衝突で 40ダメ",
                                     .en = "Bound foe collisions deal 40 dmg"},
    [TEXT_UPG_TAILWIND_NAME] = {.ja = "追い風", .en = "Tailwind"},
    [TEXT_UPG_TAILWIND_LV1] = {.ja = "偏向弾の追尾力 ×1.3", .en = "Deflected homing x1.3"},
    [TEXT_UPG_TAILWIND_LV2] = {.ja = "偏向弾の追尾力 ×1.6", .en = "Deflected homing x1.6"},
    [TEXT_UPG_TAILWIND_LV3] = {.ja = "追尾 ×2.0・最高速 +20%",
                               .en = "Homing x2.0 + max speed +20%"},
    [TEXT_UPG_INK_MAGNET_NAME] = {.ja = "吸墨", .en = "Ink Magnet"},
    [TEXT_UPG_INK_MAGNET_LV1] = {.ja = "墨玉の吸引範囲 170px", .en = "Orb pull range 170px"},
    [TEXT_UPG_INK_MAGNET_LV2] = {.ja = "墨玉の吸引範囲 210px", .en = "Orb pull range 210px"},
    [TEXT_UPG_INK_MAGNET_LV3] = {.ja = "250px・渦印で全墨玉吸引",
                                 .en = "250px + cyclone pulls all orbs"},
    [TEXT_UPG_CHAIN_PRIMER_NAME] = {.ja = "呼び水", .en = "Chain Primer"},
    [TEXT_UPG_CHAIN_PRIMER_LV1] = {.ja = "一筆連殺の猶予 3.2秒", .en = "Chain grace 3.2s"},
    [TEXT_UPG_CHAIN_PRIMER_LV2] = {.ja = "一筆連殺の猶予 3.8秒", .en = "Chain grace 3.8s"},
    [TEXT_UPG_CHAIN_PRIMER_LV3] = {.ja = "一筆連殺の猶予 4.5秒", .en = "Chain grace 4.5s"},
    [TEXT_UPG_DRY_MASTERY_NAME] = {.ja = "かすれの妙", .en = "Dry Mastery"},
    [TEXT_UPG_DRY_MASTERY_LV1] = {.ja = "かすれ筆の力 ×0.75", .en = "Dry brush force x0.75"},
    [TEXT_UPG_DRY_MASTERY_LV2] = {.ja = "かすれ筆の力 ×1.00", .en = "Dry brush force x1.00"},
    [TEXT_UPG_DRY_MASTERY_LV3] = {.ja = "かすれ中消費0・偏向ダメ+20%",
                                  .en = "0 dry cost + deflected dmg +20%"},
    [TEXT_UPG_SHRINE_WARD_NAME] = {.ja = "社の護符", .en = "Shrine Ward"},
    [TEXT_UPG_SHRINE_WARD_LV1] = {.ja = "社最大 HP +1・HP +1", .en = "Shrine Max HP +1, Heal +1"},
    [TEXT_UPG_SHRINE_WARD_LV2] = {.ja = "社最大 HP +2・さらに +1",
                                  .en = "Shrine Max HP +2, Heal +1"},
    [TEXT_UPG_SHRINE_WARD_LV3] = {.ja = "社最大 HP +3・さらに +1",
                                  .en = "Shrine Max HP +3, Heal +1"},
    [TEXT_UPG_DEEP_INK_NAME] = {.ja = "濃墨", .en = "Deep Ink"},
    [TEXT_UPG_DEEP_INK_LV1] = {.ja = "墨ゲージ上限 +15", .en = "Ink Max +15"},
    [TEXT_UPG_DEEP_INK_LV2] = {.ja = "墨ゲージ上限 +30", .en = "Ink Max +30"},
    [TEXT_UPG_DEEP_INK_LV3] = {.ja = "墨ゲージ上限 +45", .en = "Ink Max +45"},
    [TEXT_UPG_DEEP_MARK_NAME] = {.ja = "墨印深化", .en = "Deep Mark"},
    [TEXT_UPG_DEEP_MARK_LV1] = {.ja = "墨印倍率 ×2.2・持続 +1秒", .en = "Ink Mark x2.2, dur +1s"},
    [TEXT_UPG_DEEP_MARK_LV2] = {.ja = "墨印倍率 ×2.4・持続 +2秒", .en = "Ink Mark x2.4, dur +2s"},
    [TEXT_UPG_DEEP_MARK_LV3] = {.ja = "墨印倍率 ×2.6・持続 +3秒", .en = "Ink Mark x2.6, dur +3s"},
    [TEXT_UPG_BARRIER_NAME] = {.ja = "結界", .en = "Barrier"},
    [TEXT_UPG_BARRIER_LV1] = {.ja = "社無敵 +0.3秒", .en = "Shrine invuln +0.3s"},
    [TEXT_UPG_BARRIER_LV2] = {.ja = "社無敵 +0.6秒", .en = "Shrine invuln +0.6s"},
    [TEXT_UPG_BARRIER_LV3] = {.ja = "+0.9秒・12秒毎敵弾1発無効",
                              .en = "+0.9s + block 1 shot per 12s"},
    [TEXT_UPG_LINGERING_EMBERS_NAME] = {.ja = "残り火", .en = "Lingering Embers"},
    [TEXT_UPG_LINGERING_EMBERS_LV1] = {.ja = "炎の減衰 0.945", .en = "Fire decay 0.945"},
    [TEXT_UPG_LINGERING_EMBERS_LV2] = {.ja = "炎の減衰 0.955", .en = "Fire decay 0.955"},
    [TEXT_UPG_LINGERING_EMBERS_LV3] = {.ja = "炎の減衰 0.965", .en = "Fire decay 0.965"},
    [TEXT_UPG_STORM_BRUSH_NAME] = {.ja = "雷雲の筆", .en = "Storm Brush"},
    [TEXT_UPG_STORM_BRUSH_LV1] = {.ja = "連殺の雷がチェイン×2毎", .en = "Chain lightning every x2"},
    [TEXT_UPG_STORM_BRUSH_LV2] = {.ja = "連殺の雷の量 ×1.5", .en = "Chain storm power x1.5"},
    [TEXT_UPG_STORM_BRUSH_LV3] = {.ja = "墨昇華中の風筆に雷が混ざる",
                                  .en = "Surge strokes infuse storm"},
    [TEXT_UPG_DOUBLE_GALE_NAME] = {.ja = "二段風斬り", .en = "Double Gale"},
    [TEXT_UPG_DOUBLE_GALE_LV1] = {.ja = "風斬りの CD 0.85秒", .en = "Gale Burst CD 0.85s"},
    [TEXT_UPG_DOUBLE_GALE_LV2] = {.ja = "風斬りの CD 0.70秒", .en = "Gale Burst CD 0.70s"},
    [TEXT_UPG_DOUBLE_GALE_LV3] = {.ja = "風斬りを2回まで蓄積", .en = "Store up to 2 Gale charges"},
    [TEXT_UPG_INKSTONE_BLESSING_NAME] = {.ja = "硯の恵み", .en = "Inkstone Blessing"},
    [TEXT_UPG_INKSTONE_BLESSING_LV1] = {.ja = "硯の回復 +20%", .en = "Inkstone regen +20%"},
    [TEXT_UPG_INKSTONE_BLESSING_LV2] = {.ja = "硯の回復 +40%", .en = "Inkstone regen +40%"},
    [TEXT_UPG_INKSTONE_BLESSING_LV3] = {.ja = "硯の回復 +60%・待ち時間0",
                                        .en = "Regen +60%, 0 delay"},

    /* 15 Relics (9 Initial + 6 Unlocked) */
    [TEXT_RELIC_VERMILION_INKSTONE_NAME] = {.ja = "朱の硯", .en = "Vermilion Inkstone"},
    [TEXT_RELIC_VERMILION_INKSTONE_EFFECT] = {.ja = "筆跡200pxごとに火種を置く",
                                              .en = "Drops ember every 200px of stroke"},
    [TEXT_RELIC_VERMILION_INKSTONE_TRADEOFF] = {.ja = "墨の減衰 0.980", .en = "Ink decay 0.980"},
    [TEXT_RELIC_THUNDER_DRUM_NAME] = {.ja = "雷神の太鼓", .en = "Thunder Drum"},
    [TEXT_RELIC_THUNDER_DRUM_EFFECT] =
        {.ja = "渦印が回る間、中心へ落雷を打ち続ける（40ダメ）",
         .en = "Lightning drums on the eye while a cyclone spins (40 dmg)"},
    [TEXT_RELIC_TENGU_FAN_NAME] = {.ja = "天狗の羽団扇", .en = "Tengu Fan"},
    [TEXT_RELIC_TENGU_FAN_EFFECT] = {.ja = "風斬りが3方向（±25度・60%）に分かれる",
                                     .en = "Gale splits 3 ways (+/-25 deg, 60% power)"},
    [TEXT_RELIC_TENGU_FAN_TRADEOFF] = {.ja = "風斬りの消費 +6", .en = "Gale ink cost +6"},
    [TEXT_RELIC_INK_DYED_SHRINE_NAME] = {.ja = "墨染めの社", .en = "Ink-Dyed Shrine"},
    [TEXT_RELIC_INK_DYED_SHRINE_EFFECT] = {.ja = "社の周囲（半径6セル）から常に墨が湧く",
                                           .en = "Shrine constantly emits ink around it"},
    [TEXT_RELIC_TWIN_BRUSH_NAME] = {.ja = "連理の筆", .en = "Twin Brush"},
    [TEXT_RELIC_TWIN_BRUSH_EFFECT] = {.ja = "社を中心に点対称の筆跡も同時に描く",
                                      .en = "Mirrors strokes symmetrically across shrine"},
    [TEXT_RELIC_TWIN_BRUSH_TRADEOFF] = {.ja = "風筆の消費 ×1.3", .en = "Stroke ink cost x1.3"},
    [TEXT_RELIC_ROSARY_SWIRL_NAME] = {.ja = "数珠の渦", .en = "Rosary Swirl"},
    [TEXT_RELIC_ROSARY_SWIRL_EFFECT] = {.ja = "墨玉回収位置に小渦が起き敵弾を逸らす",
                                        .en = "Orb pickup spawns a mini swirl"},
    [TEXT_RELIC_PACT_OF_FIRE_NAME] = {.ja = "業火の契り", .en = "Pact of Fire"},
    [TEXT_RELIC_PACT_OF_FIRE_EFFECT] = {.ja = "炎分類ダメージ ×2.0", .en = "Fire damage x2.0"},
    [TEXT_RELIC_PACT_OF_FIRE_TRADEOFF] = {.ja = "社の最大 HP -2", .en = "Shrine Max HP -2"},
    [TEXT_RELIC_LINGERING_INK_NAME] = {.ja = "残墨", .en = "Lingering Ink"},
    [TEXT_RELIC_LINGERING_INK_EFFECT] = {.ja = "墨の減衰 0.993・墨印持続 +2秒",
                                         .en = "Ink decay 0.993, Ink Mark +2s"},
    [TEXT_RELIC_WIND_RETURN_NAME] = {.ja = "返し風", .en = "Wind Return"},
    [TEXT_RELIC_WIND_RETURN_EFFECT] = {.ja = "被弾直前に社から自動風斬り（12秒毎）",
                                       .en = "Auto gale from shrine before hit (12s CD)"},
    [TEXT_RELIC_SEAL_OF_TRINITY_NAME] = {.ja = "三元の印", .en = "Seal of Trinity"},
    [TEXT_RELIC_SEAL_OF_TRINITY_EFFECT] = {.ja = "三元共鳴の閾値 0.22・CD 1.2秒",
                                           .en = "Cataclysm thresh 0.22, CD 1.2s"},
    [TEXT_RELIC_INKSTORM_SECRET_NAME] = {.ja = "墨嵐の極意", .en = "Inkstorm Secret"},
    [TEXT_RELIC_INKSTORM_SECRET_EFFECT] = {.ja = "墨昇華中の全反応ダメ ×1.5",
                                           .en = "Reaction damage x1.5 in Surge"},
    [TEXT_RELIC_INKSTORM_SECRET_TRADEOFF] = {.ja = "墨昇華が連殺×8ごとになる",
                                             .en = "Ink Surge only every x8 chain"},
    [TEXT_RELIC_THUNDERFIRE_GEM_NAME] = {.ja = "雷火の宝珠", .en = "Thunderfire Gem"},
    [TEXT_RELIC_THUNDERFIRE_GEM_EFFECT] = {.ja = "爆雷地点に墨玉を1個落とす（1.5秒毎）",
                                           .en = "Thunderburst drops 1 Ink Orb (1.5s CD)"},
    [TEXT_RELIC_ONI_TILE_NAME] = {.ja = "鬼瓦", .en = "Oni Tile"},
    [TEXT_RELIC_ONI_TILE_EFFECT] = {.ja = "中量も叩きつけ即撃破・重量を1段軽減",
                                    .en = "Slam one-shots medium; lightens heavy"},
    [TEXT_RELIC_ENDLESS_BRUSH_NAME] = {.ja = "無尽の筆", .en = "Endless Brush"},
    [TEXT_RELIC_ENDLESS_BRUSH_EFFECT] = {.ja = "硯の自然回復 ×2.5", .en = "Inkstone regen x2.5"},
    [TEXT_RELIC_ENDLESS_BRUSH_TRADEOFF] = {.ja = "墨ゲージ上限 -40", .en = "Ink Max -40"},
    [TEXT_RELIC_NIGHT_PARADE_SCROLL_NAME] = {.ja = "百鬼夜行の巻物", .en = "Night Parade Scroll"},
    [TEXT_RELIC_NIGHT_PARADE_SCROLL_EFFECT] =
        {.ja = "獲得墨晶 ×1.5・撃破時墨玉 +1（龍玉除く）",
         .en = "Crystals x1.5, +1 Orb/kill (excl. Dragon Orbs)"},
    [TEXT_RELIC_NIGHT_PARADE_SCROLL_TRADEOFF] = {.ja = "増援間隔×0.75・同時上限+2",
                                                 .en = "Spawn interval x0.75, max alive +2"},

    /* 4 Bokuan Permanent Upgrades */
    [TEXT_SHOP_UPG_SHRINE_HP_NAME] = {.ja = "社の加護", .en = "Shrine Blessing"},
    [TEXT_SHOP_UPG_SHRINE_HP_DESC] = {.ja = "社の最大 HP +1 / +2 / +3",
                                      .en = "Shrine Max HP +1 / +2 / +3"},
    [TEXT_SHOP_UPG_INK_MAX_NAME] = {.ja = "大きな硯", .en = "Grand Inkstone"},
    [TEXT_SHOP_UPG_INK_MAX_DESC] = {.ja = "墨ゲージ上限 +10 / +20 / +30",
                                    .en = "Ink Max +10 / +20 / +30"},
    [TEXT_SHOP_UPG_REROLLS_NAME] = {.ja = "再考の札", .en = "Scroll of Rethink"},
    [TEXT_SHOP_UPG_REROLLS_DESC] = {.ja = "幕ごとのリロール回数 2 / 3回",
                                    .en = "Rerolls per act: 2 / 3"},
    [TEXT_SHOP_UPG_INK_REGEN_NAME] = {.ja = "早墨", .en = "Swift Grinding"},
    [TEXT_SHOP_UPG_INK_REGEN_DESC] = {.ja = "硯の自然回復 +10% / +20% / +30%",
                                      .en = "Ink regen +10% / +20% / +30%"},

    /* 6 Bokuan Relic Unlocks */
    [TEXT_SHOP_RELIC_0_NAME] = {.ja = "三元の印", .en = "Seal of Trinity"},
    [TEXT_SHOP_RELIC_0_DESC] = {.ja = "三元共鳴の閾値 0.22・CD 1.2秒",
                                .en = "Cataclysm thresh 0.22, CD 1.2s"},
    [TEXT_SHOP_RELIC_1_NAME] = {.ja = "墨嵐の極意", .en = "Inkstorm Secret"},
    [TEXT_SHOP_RELIC_1_DESC] = {.ja = "墨昇華中の反応ダメ ×1.5（連殺×8ごと）",
                                .en = "Surge reaction dmg x1.5 (per x8 chain)"},
    [TEXT_SHOP_RELIC_2_NAME] = {.ja = "雷火の宝珠", .en = "Thunderfire Gem"},
    [TEXT_SHOP_RELIC_2_DESC] = {.ja = "爆雷地点に墨玉を1個落とす",
                                .en = "Thunderburst drops 1 Ink Orb"},
    [TEXT_SHOP_RELIC_3_NAME] = {.ja = "鬼瓦", .en = "Oni Tile"},
    [TEXT_SHOP_RELIC_3_DESC] = {.ja = "中量も叩きつけ即撃破・重量を軽減",
                                .en = "Slam one-shots medium; lightens heavy"},
    [TEXT_SHOP_RELIC_4_NAME] = {.ja = "無尽の筆", .en = "Endless Brush"},
    [TEXT_SHOP_RELIC_4_DESC] = {.ja = "硯回復 ×2.5（墨上限 -40）",
                                .en = "Ink regen x2.5 (Ink Max -40)"},
    [TEXT_SHOP_RELIC_5_NAME] = {.ja = "百鬼夜行の巻物", .en = "Night Parade Scroll"},
    [TEXT_SHOP_RELIC_5_DESC] = {.ja = "墨晶 ×1.5・墨玉 +1（増援強化）",
                                .en = "Crystals x1.5, Orbs +1 (denser waves)"},

    /* 3 Brush Styles */
    [TEXT_BRUSH_HEAVY_NAME] = {.ja = "豪筆", .en = "Heavy Brush"},
    [TEXT_BRUSH_HEAVY_DESC] = {.ja = "太く強い筆致。偏向と叩きつけのバランス型",
                               .en = "Bold wide strokes for deflection and slams"},
    [TEXT_BRUSH_HEAVY_STATS] = {.ja = "半径×1.25 / 力×1.2 / 消費×1.15 / 風斬り×1.25",
                                .en = "Rad x1.25 / Force x1.2 / Cost x1.15 / Gale x1.25"},
    [TEXT_BRUSH_HEAVY_REC] = {.ja = "烈風・墨道", .en = "Gale / Inkway"},
    [TEXT_BRUSH_EMBER_NAME] = {.ja = "朱筆", .en = "Ember Brush"},
    [TEXT_BRUSH_EMBER_DESC] = {.ja = "筆跡と風斬りに火種を宿す高火力型",
                               .en = "Weaves embers into strokes and Gale Burst"},
    [TEXT_BRUSH_EMBER_STATS] = {.ja = "72px毎火種 / 風斬り炎0.35 / 消費×1.06",
                                .en = "Ember 72px / Gale fire 0.35 / Cost x1.06"},
    [TEXT_BRUSH_EMBER_REC] = {.ja = "紅蓮・雷霆", .en = "Blaze / Thunder"},
    [TEXT_BRUSH_QUILL_NAME] = {.ja = "細筆", .en = "Quill Brush"},
    [TEXT_BRUSH_QUILL_DESC] = {.ja = "軽く速い筆致。帯電渦印と墨玉回収で手数を稼ぐ",
                               .en = "Nimble strokes with charged cyclones and orb pull"},
    [TEXT_BRUSH_QUILL_STATS] = {.ja = "消費×0.85 / 渦CD16秒+雷 / 見切り弾に雷 / 吸引×1.3",
                                .en =
                                    "Cost x0.85 / Cyclone 16s+Storm / Just shots zap / Pull x1.3"},
    [TEXT_BRUSH_QUILL_REC] = {.ja = "雷霆・墨道", .en = "Thunder / Inkway"},

    /* 8 First-time Control & Reaction Hints */
    [TEXT_HINT_STROKE] = {.ja = "左ドラッグで風を描き、矢を逸らせ",
                          .en = "Drag left mouse to paint wind and deflect arrows"},
    [TEXT_HINT_CYCLONE_FIREBALL] = {.ja = "右クリックの渦印で、火球を墨に巻き込め",
                                    .en = "Right-click Cyclone to pull fireballs into ink"},
    [TEXT_HINT_GALE_UMBRELLA] = {.ja = "Space の風斬りで壁へ叩きつけろ",
                                 .en = "Press Space for Gale Burst to slam foes into walls"},
    [TEXT_HINT_INK_REGEN] = {.ja = "筆を離すと、硯で墨が戻る",
                             .en = "Release the brush to refill ink at the inkstone"},
    [TEXT_HINT_REACT_BLAZING] = {.ja = "紅蓮墨嵐：墨と炎が燃え広がり、通過弾が炎上弾になる",
                                 .en = "Blazing Inkstorm: Ink+Fire burns foes and ignites shots"},
    [TEXT_HINT_REACT_TEMPEST] = {.ja = "雷墨連鎖：墨の上の雷が、近くの敵へ次々と跳ねる",
                                 .en = "Tempest Lightning: Storm over ink chains between foes"},
    [TEXT_HINT_REACT_THUNDERBURST] = {.ja = "爆雷：炎と雷が交わり、重敵も吹き飛ぶ爆風が起きる",
                                      .en = "Thunderburst: Fire+Storm blasts even heavy foes away"},
    [TEXT_HINT_REACT_CATACLYSM] = {.ja = "三元共鳴：墨・炎・雷が重なり、大爆風と広域雷撃を放つ",
                                   .en = "Cataclysm: Ink+Fire+Storm unleashes a massive blast"},

    /* Lobby, Brush Select, Bokuan, Settings, Pause */
    [TEXT_LOBBY_SUBTITLE] = {.ja = "水墨流体アクション・ローグライト",
                             .en = "Sumi-e Fluid Action Roguelite"},
    [TEXT_LOBBY_SORTIE] = {.ja = "出陣", .en = "Sortie"},
    [TEXT_LOBBY_GUIDE] = {.ja = "遊び方", .en = "How to Play"},
    [TEXT_LOBBY_GUIDE_BADGE] = {.ja = "はじめて", .en = "GUIDE"},
    [TEXT_LOBBY_BOKUAN] = {.ja = "墨庵", .en = "Bokuan"},
    [TEXT_LOBBY_SETTINGS] = {.ja = "設定", .en = "Settings"},
    [TEXT_LOBBY_QUIT] = {.ja = "終了", .en = "Quit"},
    [TEXT_LOBBY_CRYSTALS] = {.ja = "所持墨晶", .en = "Crystals"},
    [TEXT_LOBBY_BEST_ACT] = {.ja = "最高到達", .en = "Best Act"},
    [TEXT_LOBBY_BEST_SCORE] = {.ja = "最高スコア", .en = "Best Score"},
    [TEXT_LOBBY_CLEARS] = {.ja = "累計クリア", .en = "Clears"},
    [TEXT_LOBBY_CANVAS_HINT] =
        {.ja = "左ドラッグで試し描き・右クリック/E 渦印・Q/中ボタン 逆渦・Space 風斬り",
         .en = "Drag: paint / RMB or E: Cyclone / Q or MMB: Reverse / Space: Gale"},
    [TEXT_LOBBY_TEST_BRUSH] = {.ja = "試し筆", .en = "Test Brush"},
    [TEXT_HUD_REMAINING] = {.ja = "あと", .en = "left"},
    [TEXT_REWARD_FALLBACK_SINGLE_HINT] = {.ja = "1 / 4 またはクリックで社を修繕",
                                          .en = "Press 1 or 4, or click, to repair"},
    [TEXT_SETTINGS_UNAVAILABLE] = {.ja = "OFF (非対応)", .en = "OFF (N/A)"},

    [TEXT_BRUSH_SELECT_TITLE] = {.ja = "筆を選べ", .en = "Select Your Brush"},
    [TEXT_BRUSH_SELECT_HINT] = {.ja = "1〜3 またはクリックで出陣　上下で位階　Esc で戻る",
                                .en = "1-3 or click: Sortie   Up/Down: Rank   Esc: Back"},
    [TEXT_BRUSH_REC_LABEL] = {.ja = "推奨軸: ", .en = "Recommended: "},

    [TEXT_BOKUAN_TITLE] = {.ja = "墨庵", .en = "Bokuan Shop"},
    [TEXT_BOKUAN_UPGRADES_HDR] = {.ja = "恒久強化", .en = "Permanent Upgrades"},
    [TEXT_BOKUAN_RELICS_HDR] = {.ja = "大遺物の解放", .en = "Relic Unlocks"},
    [TEXT_BOKUAN_MAXED] = {.ja = "最大", .en = "MAX"},
    [TEXT_BOKUAN_UNLOCKED] = {.ja = "解放済", .en = "Unlocked"},
    [TEXT_BOKUAN_COST_UNIT] = {.ja = "墨晶", .en = "Cr"},
    [TEXT_BOKUAN_BACK] = {.ja = "ロビーへ戻る [Esc]", .en = "Back to Lobby [Esc]"},
    [TEXT_BOKUAN_HINT] = {.ja = "クリックまたは Enter で購入　Esc で戻る",
                          .en = "Click or Enter to purchase, Esc to return"},

    [TEXT_SETTINGS_TITLE] = {.ja = "設定", .en = "Settings"},
    [TEXT_SETTINGS_MASTER] = {.ja = "マスター音量", .en = "Master Volume"},
    [TEXT_SETTINGS_BGM] = {.ja = "BGM 音量", .en = "BGM Volume"},
    [TEXT_SETTINGS_SE] = {.ja = "SE 音量", .en = "SE Volume"},
    [TEXT_SETTINGS_FULLSCREEN] = {.ja = "全画面表示", .en = "Fullscreen"},
    [TEXT_SETTINGS_POST] = {.ja = "ポストシェーダ", .en = "Post Shader"},
    [TEXT_SETTINGS_SHAKE] = {.ja = "画面揺れ", .en = "Screen Shake"},
    [TEXT_SETTINGS_HINTS] = {.ja = "操作ヒント", .en = "Control Hints"},
    [TEXT_SETTINGS_LANG] = {.ja = "表示言語", .en = "Language"},
    [TEXT_SETTINGS_LANG_AUTO] = {.ja = "自動", .en = "Auto"},
    [TEXT_SETTINGS_LANG_JA] = {.ja = "日本語", .en = "Japanese"},
    [TEXT_SETTINGS_LANG_EN] = {.ja = "English", .en = "English"},
    [TEXT_SETTINGS_REDUCE_FLASH] = {.ja = "閃光軽減", .en = "Reduce Flash"},
    [TEXT_SETTINGS_CURSOR_SCALE] = {.ja = "カーソル倍率", .en = "Cursor Scale"},
    [TEXT_SETTINGS_RESET_HINTS] = {.ja = "初回ヒントを初期化", .en = "Reset First-Time Hints"},
    [TEXT_SETTINGS_RESET_DEFAULTS] = {.ja = "設定を既定に戻す", .en = "Reset Settings to Default"},
    [TEXT_SETTINGS_NOTICE_HINTS] = {.ja = "初回ヒントを初期化しました",
                                    .en = "First-time hints reset"},
    [TEXT_SETTINGS_NOTICE_DEFAULTS] = {.ja = "設定を既定に戻しました",
                                       .en = "Settings restored to defaults"},
    [TEXT_SETTINGS_ON] = {.ja = "ON", .en = "ON"},
    [TEXT_SETTINGS_OFF] = {.ja = "OFF", .en = "OFF"},
    [TEXT_SETTINGS_BACK] = {.ja = "戻る [Esc]", .en = "Back [Esc]"},
    [TEXT_SETTINGS_HINT] = {.ja = "左右 / クリックで変更　Esc で保存して戻る",
                            .en = "Left/Right or click to adjust, Esc to save"},

    [TEXT_PAUSE_TITLE] = {.ja = "一時停止", .en = "Paused"},
    [TEXT_PAUSE_RESUME] = {.ja = "再開", .en = "Resume"},
    [TEXT_PAUSE_RESTART] = {.ja = "最初から", .en = "Restart"},
    [TEXT_PAUSE_SETTINGS] = {.ja = "設定", .en = "Settings"},
    [TEXT_PAUSE_LOBBY] = {.ja = "ロビーへ戻る", .en = "Return to Lobby"},
    [TEXT_PAUSE_BUILD_HDR] = {.ja = "所持強化札・大遺物", .en = "Owned Upgrades & Relics"},
    [TEXT_PAUSE_NONE] = {.ja = "なし", .en = "None"},
    [TEXT_PAUSE_CONFIRM_MSG] = {.ja = "現在の出陣を敗北として精算します。よろしいですか？",
                                .en = "End this run as a defeat and settle crystals?"},
    [TEXT_PAUSE_CONFIRM_YES] = {.ja = "はい", .en = "Yes"},
    [TEXT_PAUSE_CONFIRM_NO] = {.ja = "いいえ", .en = "No"},

    /* Result Screen */
    [TEXT_RESULT_VICTORY] = {.ja = "勝利　社を護り抜いた", .en = "VICTORY - Shrine Preserved"},
    [TEXT_RESULT_DEFEAT] = {.ja = "落墨　社の灯は消えた", .en = "DEFEAT - The Shrine Fell"},
    [TEXT_RESULT_REACHED] = {.ja = "到達", .en = "Reached"},
    [TEXT_RESULT_SCORE] = {.ja = "スコア", .en = "Score"},
    [TEXT_RESULT_KILLS] = {.ja = "撃破数", .en = "Kills"},
    [TEXT_RESULT_MAX_CHAIN] = {.ja = "最大連殺", .en = "Max Chain"},
    [TEXT_RESULT_REACTIONS] = {.ja = "属性反応", .en = "Reactions"},
    [TEXT_RESULT_REACTIONS_HDR] = {.ja = "属性反応の戦果", .en = "Elemental Reactions"},
    [TEXT_RESULT_BREAKDOWN_HDR] = {.ja = "墨晶の内訳", .en = "Crystal Breakdown"},
    [TEXT_RESULT_BLAZING_LABEL] = {.ja = "紅蓮墨嵐", .en = "Blazing"},
    [TEXT_RESULT_TEMPEST_LABEL] = {.ja = "雷墨連鎖", .en = "Tempest"},
    [TEXT_RESULT_THUNDERBURST_LABEL] = {.ja = "爆雷", .en = "Thunderburst"},
    [TEXT_RESULT_CATACLYSM_LABEL] = {.ja = "三元共鳴", .en = "Cataclysm"},
    [TEXT_RESULT_UPGRADES] = {.ja = "取得した札", .en = "Upgrades"},
    [TEXT_RESULT_RELICS] = {.ja = "大遺物", .en = "Relics"},
    [TEXT_RESULT_SEED] = {.ja = "シード", .en = "Seed"},
    [TEXT_RESULT_CRYSTALS] = {.ja = "墨晶精算", .en = "Ink Crystals"},
    [TEXT_RESULT_CRYSTALS_PREVIEW] = {.ja = "墨晶内訳（未精算）", .en = "Ink Crystals (Preview)"},
    [TEXT_RESULT_CRYSTALS_PREVIEW_SHORT] = {.ja = "墨晶（未精算）", .en = "Crystals (Preview)"},
    [TEXT_RESULT_CRYSTAL_ACTS] = {.ja = "幕踏破", .en = "Acts"},
    [TEXT_RESULT_CRYSTAL_KILLS] = {.ja = "撃破", .en = "Kills"},
    [TEXT_RESULT_CRYSTAL_CHAIN] = {.ja = "最大連殺", .en = "Max Chain"},
    [TEXT_RESULT_CRYSTAL_REACTIONS] = {.ja = "反応", .en = "Reactions"},
    [TEXT_RESULT_CRYSTAL_ENDLESS] = {.ja = "エンドレス", .en = "Endless"},
    [TEXT_RESULT_CRYSTAL_BONUS] = {.ja = "巻物ボーナス", .en = "Scroll Bonus"},
    [TEXT_RESULT_CRYSTAL_BONUS_SHORT] = {.ja = "巻物", .en = "Scroll"},
    [TEXT_RESULT_CRYSTAL_TOTAL] = {.ja = "獲得計", .en = "Earned"},
    [TEXT_RESULT_CRYSTAL_OWNED] = {.ja = "所持計", .en = "Total Owned"},
    [TEXT_RESULT_MORE_ITEMS] = {.ja = "他", .en = "more"},
    [TEXT_RESULT_ENDLESS] = {.ja = "エンドレスへ進む", .en = "Enter Endless"},
    [TEXT_RESULT_TO_LOBBY] = {.ja = "ロビーへ戻る", .en = "Return to Lobby"},
    [TEXT_RESULT_PLAY_AGAIN] = {.ja = "再出陣", .en = "Play Again"},

    /* Illustrated How-to-Play Guide */
    [TEXT_GUIDE_PREV] = {.ja = "< 前の頁", .en = "< Prev"},
    [TEXT_GUIDE_NEXT] = {.ja = "次の頁 >", .en = "Next >"},
    [TEXT_GUIDE_CLOSE] = {.ja = "閉じる [Esc]", .en = "Close [Esc]"},
    [TEXT_GUIDE_FINISH] = {.ja = "閉じる [Enter]", .en = "Done [Enter]"},
    [TEXT_GUIDE_NAV_HINT] = {.ja = "← / → ページ送り・数字 1-8・Esc 戻る",
                             .en = "Left / Right: Page  *  Keys 1-8  *  Esc: Back"},
    [TEXT_GUIDE_TIP_TAG] = {.ja = "心得", .en = "TIP"},
    [TEXT_GUIDE_S0_TITLE] = {.ja = "基本ルール — 社を守り、波を祓え",
                             .en = "Core Rules - Protect the Shrine"},
    [TEXT_GUIDE_S0_H1] = {.ja = "中央の「社」を敵と弾から守れ", .en = "Defend the Center Shrine"},
    [TEXT_GUIDE_S0_B1] =
        {.ja =
             "四方から迫る敵や弾が中央の社に触れると灯火が減り、すべて消えると落墨（敗北）となる。",
         .en = "Foes and shots converge from all sides. Losing every shrine flame ends the run."},
    [TEXT_GUIDE_S0_H2] = {.ja = "「あと N 体」を祓って波を突破",
                          .en = "Clear the Remaining Enemy Quota"},
    [TEXT_GUIDE_S0_B2] =
        {.ja = "画面上部の黒い討伐札が目標数。波を突破するたびに強化札を1枚選べる。",
         .en = "Watch the dark top counter for remaining foes. Clearing a wave grants a Blessing."},
    [TEXT_GUIDE_S0_H3] = {.ja = "三つの波の先に「主（ボス）」",
                          .en = "Face the Boss After 3 Waves"},
    [TEXT_GUIDE_S0_B3] =
        {.ja = "各幕3波の後に主が出現。撃破で大遺物を得て次の幕へ進み、第三幕の主を討てば勝利（エン"
               "ドレス解放）。",
         .en = "Beat each Act Boss for a Great Relic & next Act; clearing Act 3 wins and unlocks "
               "Endless."},
    [TEXT_GUIDE_S0_TIP] =
        {.ja = "まずは画面上部の「あと N 体」と社の灯火を見ながら、近づく矢や敵を風で押し返そう。",
         .en = "Keep an eye on the dark remaining counter and push incoming shots away from the "
               "Shrine."},
    [TEXT_GUIDE_D0_PROTECT] = {.ja = "社を守る", .en = "Protect Shrine"},
    [TEXT_GUIDE_D0_THREAT] = {.ja = "敵・弾の接近", .en = "Foes & Shots"},
    [TEXT_GUIDE_D0_TARGET] = {.ja = "討伐目標（上部の黒札）", .en = "Quota Counter (Top HUD)"},
    [TEXT_GUIDE_D0_STEP1] = {.ja = "波 1〜3", .en = "Waves 1-3"},
    [TEXT_GUIDE_D0_STEP2] = {.ja = "主（ボス）", .en = "Act Boss"},
    [TEXT_GUIDE_D0_STEP3] = {.ja = "強化札・遺物", .en = "Blessing / Relic"},
    [TEXT_GUIDE_S1_TITLE] = {.ja = "墨の操作 — 風筆・渦印・風斬り",
                             .en = "Brush Controls - Stroke, Cyclone, Gale"},
    [TEXT_GUIDE_S1_H1] = {.ja = "左ドラッグ：風筆（流れと墨を生む）",
                          .en = "Left Drag: Paint Ink & Wind"},
    [TEXT_GUIDE_S1_B1] =
        {.ja = "和紙に墨を引き、筆の向きへ強い風を起こす。敵弾を逸らし墨で染める基本技。",
         .en = "Drag across the washi to lay ink and push currents that bend arrows and orbs."},
    [TEXT_GUIDE_S1_H2] = {.ja = "右クリック / E：渦印（大技）　Q / 中ボタン：逆渦印",
                          .en = "RMB / E: Cyclone (Ultimate)  Q / MMB: Reverse"},
    [TEXT_GUIDE_S1_B2] =
        {.ja = "大渦で敵・弾・火球を一気に巻き込む大技（再使用 20 秒・風返し成功で 4 秒へ短縮）。"
               "1.5 秒以内に逆渦印（Shift+右クリックも可）を並べると噴流が生まれる。",
         .en = "Huge vortex ultimate (20s CD; Gale Counter caps CD at 4s). Pair Reverse (also "
               "Shift+RMB) within 1.5s to fire a jet."},
    [TEXT_GUIDE_S1_H3] = {.ja = "Space：風斬り（強烈な吹き飛ばし）",
                          .en = "Space: Gale Burst (Knockback)"},
    [TEXT_GUIDE_S1_B3] =
        {.ja = "カーソル移動方向へ鋭い烈風を放ち、敵を壁や柱へ激しく叩き飛ばす。",
         .en = "Unleash a sharp wind slash along your aim direction to hurl foes into walls."},
    [TEXT_GUIDE_S1_TIP] =
        {.ja = "筆を離すと硯で墨が素早く回復！敵が落とす墨玉を拾えば戦いながら補給できる。",
         .en = "Release the mouse to refill ink quickly, and sweep through dropped Ink Orbs."},
    [TEXT_GUIDE_D1_KEY_DRAG] = {.ja = "左ドラッグ", .en = "L-Drag"},
    [TEXT_GUIDE_D1_CAP_DRAG] = {.ja = "風筆（流れを生む）", .en = "Wind Brush"},
    [TEXT_GUIDE_D1_KEY_INK] = {.ja = "墨ゲージ", .en = "Ink Ring"},
    [TEXT_GUIDE_D1_CAP_INK] = {.ja = "離して回復・墨玉回収", .en = "Release to Refill + Orbs"},
    [TEXT_GUIDE_D1_DRY] = {.ja = "かすれ", .en = "Dry"},
    [TEXT_GUIDE_D1_KEY_CYC] = {.ja = "右クリック / E", .en = "RMB / E"},
    [TEXT_GUIDE_D1_CAP_CYC] = {.ja = "渦印（敵と弾を吸う）", .en = "Cyclone (Pulls Foes)"},
    [TEXT_GUIDE_D1_KEY_CYC_REV] = {.ja = "Q / 中ボタン", .en = "Q / MMB"},
    [TEXT_GUIDE_D1_CAP_CYC_REV] = {.ja = "逆渦印（反時計回り）", .en = "Reverse Cyclone (CCW)"},
    [TEXT_GUIDE_D1_KEY_GALE] = {.ja = "Space", .en = "Space"},
    [TEXT_GUIDE_D1_CAP_GALE] = {.ja = "風斬り（吹き飛ばし）", .en = "Gale (Knockback)"},
    [TEXT_GUIDE_S2_TITLE] = {.ja = "ダメージの入り方 — 弾返し ＆ 叩きつけ",
                             .en = "Dealing Damage - Deflect & Wall Slam"},
    [TEXT_GUIDE_S2_H1] = {.ja = "敵弾を風で曲げて撃ち返す（弾返し）",
                          .en = "Deflect Enemy Shots Back at Foes"},
    [TEXT_GUIDE_S2_B1] =
        {.ja = "弓妖の矢や火球を風筆・渦印で大きく曲げると味方弾になり、敵へ自動追尾する。",
         .en = "Curve arrows or fireballs sharply with wind to turn them into homing ally shots."},
    [TEXT_GUIDE_S2_H2] = {.ja = "壁や岩柱へ叩きつける（叩きつけ）",
                          .en = "Slam Foes Into Walls & Pillars"},
    [TEXT_GUIDE_S2_B2] =
        {.ja = "風斬りや強い風で敵を画面端・岩柱・別の敵にぶつけると大ダメージ！軽量敵は即撃破。",
         .en = "Blast enemies into edges, rock pillars, or each other for heavy slam damage."},
    [TEXT_GUIDE_S2_H3] = {.ja = "濃い墨で染めて「墨印」を刻め",
                          .en = "Soak Foes With Ink for Ink Mark"},
    [TEXT_GUIDE_S2_B3] =
        {.ja = "濃い墨を通った敵には一定時間「墨印」が付き、その間の被ダメージが通常約2倍・主約1."
               "5倍になる。",
         .en = "Dense ink applies a timed Ink Mark: marked foes take ~2x damage (~1.5x on bosses) "
               "while it lasts."},
    [TEXT_GUIDE_S2_TIP] =
        {.ja = "筆で直接なぞるだけでは敵は倒れない！「弾返し」「叩きつけ」「属性反応」の3つが主砲だ"
               "。",
         .en =
             "Strokes alone do not hurt foes - Deflection, Slams, and Reactions are your weapons."},
    [TEXT_GUIDE_D2_STRIP1] = {.ja = "① 弾返し", .en = "1. Deflect"},
    [TEXT_GUIDE_D2_DEFLECT] = {.ja = "弾返し！", .en = "Deflected!"},
    [TEXT_GUIDE_D2_STRIP2] = {.ja = "② 叩きつけ ＆ 墨印", .en = "2. Slam & Ink Mark"},
    [TEXT_GUIDE_D2_MARK] = {.ja = "墨印 約2倍", .en = "Ink Mark ~2x"},
    [TEXT_GUIDE_S3_TITLE] = {.ja = "炎と雷の属性反応 — 4大反応図鑑",
                             .en = "Elemental Reactions - 4 Core Combos"},
    [TEXT_GUIDE_S3_H1] = {.ja = "紅蓮墨嵐（墨＋炎）＆ 雷墨連鎖（墨＋雷）",
                          .en = "Blazing (Ink+Fire) & Tempest (Ink+Storm)"},
    [TEXT_GUIDE_S3_B1] =
        {.ja = "炎は墨を燃やして広げ、通過弾を炎上弾に変える。雷は墨上の敵へ連鎖雷撃を飛ばす。",
         .en =
             "Fire spreads across ink and ignites shots. Storm arcs lightning across inked foes."},
    [TEXT_GUIDE_S3_H2] = {.ja = "爆雷（炎＋雷）で重敵ごと吹き飛ばせ",
                          .en = "Thunderburst (Fire + Storm) Blast"},
    [TEXT_GUIDE_S3_B2] =
        {.ja = "炎と雷が重なると大爆発！重い石鬼や密集した群れも一気に吹き飛ばし叩きつけを狙える。",
         .en = "Fire meets Storm for an explosive blast that knocks back even heavy Stone Oni."},
    [TEXT_GUIDE_S3_H3] = {.ja = "三元共鳴（墨＋炎＋雷）は最強の一掃技",
                          .en = "Cataclysm (Ink + Fire + Storm)"},
    [TEXT_GUIDE_S3_B3] =
        {.ja = "三属性すべてを重ねると黄金の円相が炸裂！画面広域に大ダメージと連鎖雷撃を放つ。",
         .en =
             "Uniting all three elements triggers a golden enso shockwave that clears the field."},
    [TEXT_GUIDE_S3_TIP] =
        {.ja = "提灯妖の火球・雷球を渦印で墨溜まりへ巻き込むと、狙って大反応を起こせる！",
         .en =
             "Pull Lantern fireballs and storm orbs into an ink pool with Cyclone for big combos."},
    [TEXT_GUIDE_D3_EQ_BLAZE] = {.ja = "墨 ＋ 炎", .en = "Ink + Fire"},
    [TEXT_GUIDE_D3_SUB_BLAZE] = {.ja = "炎上拡大・継続ダメ", .en = "Spreading Burn & Fire Shots"},
    [TEXT_GUIDE_D3_EQ_STORM] = {.ja = "墨 ＋ 雷", .en = "Ink + Storm"},
    [TEXT_GUIDE_D3_SUB_STORM] = {.ja = "近くの敵へ連鎖雷撃", .en = "Chain Lightning Between Foes"},
    [TEXT_GUIDE_D3_EQ_BURST] = {.ja = "炎 ＋ 雷", .en = "Fire + Storm"},
    [TEXT_GUIDE_D3_SUB_BURST] = {.ja = "大爆発＋大吹き飛ばし",
                                 .en = "Huge Blast + Heavy Knockback"},
    [TEXT_GUIDE_D3_EQ_CATA] = {.ja = "墨 ＋ 炎 ＋ 雷", .en = "Ink + Fire + Storm"},
    [TEXT_GUIDE_D3_SUB_CATA] = {.ja = "最強の広範囲一掃！", .en = "Ultimate Wide-Area Wipe!"},
    [TEXT_GUIDE_S4_TITLE] = {.ja = "連殺・強化・墨庵 — 上達の心得",
                             .en = "Chains, Blessings & Bokuan Mastery"},
    [TEXT_GUIDE_S4_H1] = {.ja = "一筆連殺×5ごとに「墨昇華」を発動",
                          .en = "Every x5 Chain Triggers Ink Surge"},
    [TEXT_GUIDE_S4_B1] =
        {.ja = "撃破を途切れさせず5連殺ごとに墨昇華へ突入！全技の墨消費が減り、筆勢と幅が強化さ"
               "れる。",
         .en =
             "Every fifth kill in a row triggers Ink Surge: it reduces ink cost for all skills and "
             "gives stronger, wider strokes."},
    [TEXT_GUIDE_S4_H2] = {.ja = "同じ軸の強化札を重ねて型を極めよ",
                          .en = "Stack Blessings Along a Chosen Axis"},
    [TEXT_GUIDE_S4_B2] =
        {.ja = "紅蓮・雷霆・烈風・墨道の4軸から軸を絞ると相乗効果が爆発。大遺物でさらに化ける。",
         .en = "Focus on Blaze, Thunder, Gale, or Inkway synergies - then amplify with Relics."},
    [TEXT_GUIDE_S4_H3] = {.ja = "持ち帰った墨晶は「墨庵」で永続強化",
                          .en = "Spend Ink Crystals in the Bokuan"},
    [TEXT_GUIDE_S4_B3] =
        {.ja = "落墨しても墨晶は貯まる！社の最大HPや墨上限を上げ、強力な大遺物を解放しよう。",
         .en = "Even defeats earn Ink Crystals. Upgrade Shrine HP, Ink Max, and unlock Relics."},
    [TEXT_GUIDE_S4_TIP] =
        {.ja = "ロビー右側の和紙では豪筆・朱筆・細筆をいつでも試し描きできる。手に馴染む筆で出陣し"
               "よう！",
         .en = "Test Heavy, Ember, and Quill brushes right on the Lobby paper before you Sortie!"},
    [TEXT_GUIDE_D4_SURGE_SUB] = {.ja = "消費軽減＆筆勢強化", .en = "Lower Cost & Stronger Strokes"},
    [TEXT_GUIDE_D4_BLESS_HDR] = {.ja = "強化札の相乗効果", .en = "Blessing Synergy"},
    [TEXT_GUIDE_D4_BLESS_AXIS3] = {.ja = "烈風・墨道", .en = "Gale / Inkway"},
    [TEXT_GUIDE_D4_BOKUAN_SUB] = {.ja = "墨晶で永続強化＆大遺物解放",
                                  .en = "Permanent Upgrades & Relics"},
    [TEXT_GUIDE_S5_TITLE] = {.ja = "主（ボス）討伐と無尽 — 崩し・大隙・秘技反撃",
                             .en = "Boss Mastery & Endless - Stagger, Break & Counters"},
    [TEXT_GUIDE_S5_H1] = {.ja = "金色の「崩しゲージ」で大隙＋墨昇華",
                          .en = "Fill the Gold Stagger Bar for Break + Surge"},
    [TEXT_GUIDE_S5_B1] =
        {.ja = "大天狗は弾返し・反撃、鵺と龍は属性反応でも金ゲージが溜まり（鵺は着地叩きつけ即発動"
               "）、満タンで大隙（被ダメ1.5倍）＋墨昇華！",
         .en = "Deflects and counters (plus reactions on Nue/Ryu, or grounded Nue slams) fill the "
               "gold bar for BREAK (1.5x) + Surge!"},
    [TEXT_GUIDE_S5_H2] = {.ja = "主のギミックは墨と風で撃ち返せる",
                          .en = "Counter Boss Gimmicks With Wind & Ink"},
    [TEXT_GUIDE_S5_B2] = {.ja = "逆渦には渦印で「風返し」、浮く紅羽は墨風で「羽返し」、赤い落雷円は"
                                "濃い墨を敷けば「避雷反撃」に変わる！",
                          .en = "Clash vortices with Cyclone, launch Crimson Feathers with inked "
                                "wind, and ink red lightning rings to zap back!"},
    [TEXT_GUIDE_S5_H3] = {.ja = "無尽百鬼夜行の強襲主と双主降臨",
                          .en = "Endless Mode: Intruder & Dual Bosses"},
    [TEXT_GUIDE_S5_B3] = {.ja = "第三幕突破後の無尽では敵が激化し、波の途中に別種の「強襲主」が乱入"
                                "。討てば大量の墨晶と墨昇華を得られる。",
                          .en = "In Endless mode, intruding bosses raid mid-wave and pair up in "
                                "boss waves - slay them for huge crystals & Surge!"},
    [TEXT_GUIDE_S5_TIP] = {.ja = "主との戦いでは画面上部の「HPバー直下の攻略帯」に注目！構えやギミ"
                                 "ックに応じた反撃法が表示される。",
                           .en = "Watch the tactical hint strip right below the Boss HP bar - it "
                                 "updates live with counterplay cues!"},
    [TEXT_GUIDE_D5_STAGGER_LABEL] = {.ja = "崩しゲージ", .en = "Stagger Bar"},
    [TEXT_GUIDE_D5_BREAK_SURGE] = {.ja = "大隙 ＋ 墨昇華", .en = "BREAK + Ink Surge"},
    [TEXT_GUIDE_D5_BREAK_SUB] = {.ja = "被ダメ×1.5・墨消費軽減・墨玉放出",
                                 .en = "x1.5 Damage, Lower Ink Cost & Orbs"},
    [TEXT_GUIDE_D5_WIND_HDR] = {.ja = "逆渦・紅羽 → 風で反撃", .en = "Vortex & Feather -> Wind"},
    [TEXT_GUIDE_D5_WIND_SUB] = {.ja = "渦印 / 墨風で崩し＋撃ち返し",
                                .en = "Cyclone / Inked Wind Counters"},
    [TEXT_GUIDE_D5_ROD_HDR] = {.ja = "落雷円 ＋ 濃い墨", .en = "Lightning Ring + Dense Ink"},
    [TEXT_GUIDE_D5_ROD_SUB] = {.ja = "蒼金に変わり主へ雷を返す！",
                               .en = "Turns Blue-Gold to Zap Boss!"},

    /* Seals & Showcase */
    [TEXT_SEAL_PURIFY] = {.ja = "祓", .en = "P"},
    [TEXT_SEAL_SLAY] = {.ja = "討", .en = "S"},
    [TEXT_SEAL_DONE] = {.ja = "決", .en = "OK"},
    [TEXT_SEAL_SANGEN] = {.ja = "三元", .en = "TRI"},
    [TEXT_SEAL_INKSTORM] = {.ja = "墨嵐", .en = "INK"},
    [TEXT_SEAL_BREAK] = {.ja = "破", .en = "BRK"},
    [TEXT_SHOWCASE_HEADER] = {.ja = "見本帳", .en = "Showcase"},

    /* Boss action callouts, intruder UI & emaki story prose */
    [TEXT_CALLOUT_VORTEX_COUNTER] = {.ja = "風返し！", .en = "Gale Counter!"},
    [TEXT_CALLOUT_THUNDER_PIN] = {.ja = "雷縛り！", .en = "Thunder-Pin!"},
    [TEXT_CALLOUT_FEATHER_COUNTER] = {.ja = "羽返し！", .en = "Feather Counter!"},
    [TEXT_CALLOUT_LIGHTNING_ROD] = {.ja = "避雷反撃！", .en = "Lightning Rod!"},
    [TEXT_CALLOUT_BOSS_INTRUDER] = {.ja = "主乱入！", .en = "BOSS INTRUSION!"},
    [TEXT_HUD_INTRUDER_TAG] = {.ja = "強襲", .en = "RAID"},
    [TEXT_LOBBY_LORE] = {.ja = "百鬼の闇が社を呑む夜、一本の墨筆が風と嵐を呼び覚ます",
                         .en = "As yokai close on the shrine, one ink brush wakes the storm."},
    [TEXT_ACT1_LORE] = {.ja = "夜霧晴れる和紙の境。紅風の羽音が社の上空を裂く",
                        .en = "A quiet washi sanctuary - crimson wingbeats tear the night sky."},
    [TEXT_ACT2_LORE] = {.ja = "朱の鳥居と古き岩柱。雷雲の奥より獣の遠吠えが響く",
                        .en = "Vermilion torii and ancient stone - thunder howls from the dark."},
    [TEXT_ACT3_LORE] = {.ja = "山颪うねる霊峰の頂。画竜に睛が入るとき、天地が鳴動す",
                        .en =
                            "Atop the storm peak, the ink dragon wakes to shake heaven and earth."},
    [TEXT_ENDLESS_LORE] =
        {.ja = "無尽百鬼夜行 — 尽きぬ妖嵐の中、幾柱もの主が交錯し襲い来る",
         .en = "Endless Night Parade - relentless yokai and intruding lords converge."},
    [TEXT_BOSS_TENGU_LORE] = {.ja = "「紅風一閃、社の灯を吹き消さん」",
                              .en = "Crimson gusts sweep down to snuff out the shrine."},
    [TEXT_BOSS_NUE_LORE] = {.ja = "「雷鳴と夜鳴き、柱の影より牙を剥く」",
                            .en = "Thunder and night cry strike from behind the stone."},
    [TEXT_BOSS_RYU_LORE] = {.ja = "「三玉砕けし刻、一筆の龍は睛を開く」",
                            .en = "Shatter the three orbs and the ink dragon opens its eye."},
    [TEXT_BOSS_INTRUDER_LORE] =
        {.ja = "「乱入せし異界の主 — 討ち払いて墨晶を奪え」",
         .en = "An intruding yokai lord crashes the fray - slay it for crystals!"},
    [TEXT_RESULT_LORE_VICTORY] =
        {.ja = "龍脈は墨へと還り、和紙の社に朝凪が訪れた。",
         .en = "The dragon dissolves into ink, and morning calm returns to the shrine."},
    [TEXT_RESULT_LORE_ENDLESS] =
        {.ja = "無尽の百鬼夜行に刻まれし筆致は、永劫の絵巻となる。",
         .en = "Your strokes through the endless night parade endure as living scroll."},
    [TEXT_RESULT_LORE_DEFEAT] =
        {.ja = "社は墨霧に呑まれた。されど硯の墨は再び嵐を待つ。",
         .en = "The shrine fell to ink mist, yet the inkstone awaits another storm."},

    /* Overhaul: yokai, secret arts, omens, formations, ranks */
    [TEXT_ENEMY_HITODAMA_NAME] = {.ja = "人魂", .en = "Hitodama"},
    [TEXT_ENEMY_HITODAMA_INTRO] = {.ja = "群れて流れる魂火。一筆で薙ぐか円で囲い、連殺の糧とせよ",
                                   .en = "A drifting soul swarm; sweep or ring it for big chains"},
    [TEXT_ENEMY_HOROKU_NAME] = {.ja = "焙烙小僧", .en = "Bomb Imp"},
    [TEXT_ENEMY_HOROKU_INTRO] = {.ja = "導火線に火つき。敵の群れへ吹き飛ばして爆ぜさせよ",
                                 .en = "A lit bomb on legs; blow it into a crowd before it bursts"},
    [TEXT_ENEMY_TANUKI_NAME] = {.ja = "宝狸", .en = "Treasure Tanuki"},
    [TEXT_ENEMY_TANUKI_INTRO] = {.ja = "墨晶を抱えて逃げる。消える前に仕留めれば大当たり",
                                 .en = "It flees with crystals; catch it before it vanishes"},
    [TEXT_ENEMY_DARUMA_NAME] = {.ja = "達磨", .en = "Daruma"},
    [TEXT_ENEMY_DARUMA_INTRO] = {.ja = "三段重ね。風斬りで段を打ち抜き、飛んだ段を敵へ当てよ",
                                 .en = "Three stacked layers; Gale one out and into other foes"},
    [TEXT_ENEMY_MIRROR_NAME] = {.ja = "雲外鏡", .en = "Mirror Yokai"},
    [TEXT_ENEMY_MIRROR_INTRO] = {.ja = "鏡面は返し弾を跳ね返す。墨で曇らせるか背後を射抜け",
                                 .en = "Its face reflects shots; fog it with ink or strike behind"},
    [TEXT_ENEMY_NURIKABE_NAME] = {.ja = "塗壁", .en = "Nurikabe"},
    [TEXT_ENEMY_NURIKABE_INTRO] = {.ja = "流れも弾も塞ぐ壁。敵を叩きつけるか炎雷で砕け",
                                   .en = "A wall that blocks wind and shots; slam foes into it"},
    [TEXT_HINT_ENSO] = {.ja = "敵を一筆で囲むと円相封印。多く囲むほど強い",
                        .en = "Close a loop around foes to seal them; more foes, more power"},
    [TEXT_HINT_JUST_DEFLECT] = {.ja = "社の輪の内で弾を返すと見切り。威力が倍になり墨も戻る",
                                .en = "Deflect inside the shrine ring for double power and ink"},
    [TEXT_HINT_OMEN] = {.ja = "凶兆は試練と恵みの取引。自信があれば受けよ",
                        .en = "Omens trade hardship for a boon; take one if you dare"},
    [TEXT_HINT_SHISHIODOSHI] = {.ja = "鹿威しへ墨を流し込むと、溜まって墨の奔流を放つ",
                                .en = "Pour ink into the bamboo spout; it tips into a great gush"},
    [TEXT_HINT_TORII] = {.ja = "返し弾に鳥居をくぐらせると、神域の加護が宿る",
                         .en = "Send a returned shot through a torii to bless it"},
    [TEXT_HINT_TREASURE] = {.ja = "宝狸だ！ 逃げる前に仕留めよ",
                            .en = "A Treasure Tanuki! Catch it before it escapes"},
    [TEXT_HINT_OUGI] = {.ja = "二つの札が極まり、奥義の札が現れた",
                        .en = "Two mastered cards have revealed a Secret Art"},
    [TEXT_OUGI_PHOENIX_DANCE_NAME] = {.ja = "火鳥乱舞", .en = "Phoenix Dance"},
    [TEXT_OUGI_PHOENIX_DANCE_EFFECT] =
        {.ja = "炎で倒した敵から火の鳥が翔び、次の敵を追って焼く",
         .en = "Foes slain by fire release a firebird that hunts the next"},
    [TEXT_OUGI_SCORCHED_EARTH_NAME] = {.ja = "焦熱地獄", .en = "Scorched Earth"},
    [TEXT_OUGI_SCORCHED_EARTH_EFFECT] = {.ja = "燃える墨に触れた敵弾を焼き尽くし、墨に還す",
                                         .en =
                                             "Burning ink incinerates enemy shots and refunds ink"},
    [TEXT_OUGI_RAIJIN_CALL_NAME] = {.ja = "雷神招来", .en = "Raijin's Call"},
    [TEXT_OUGI_RAIJIN_CALL_EFFECT] = {.ja = "雷撃十回ごとに雷神が降り、墨印の敵すべてへ落雷する",
                                      .en = "Every 10 zaps, Raijin strikes every ink-marked foe"},
    [TEXT_OUGI_STORM_EYE_NAME] = {.ja = "磁雷渦", .en = "Storm Eye"},
    [TEXT_OUGI_STORM_EYE_EFFECT] = {.ja = "渦印の終わりに敵を引き寄せ、中心で必ず爆雷を起こす",
                                    .en =
                                        "Cyclones end by pulling foes in for a sure Thunderburst"},
    [TEXT_OUGI_TENGU_HAIL_NAME] = {.ja = "天狗礫", .en = "Tengu Hail"},
    [TEXT_OUGI_TENGU_HAIL_EFFECT] =
        {.ja = "叩きつけるたび、石礫が返し弾となって六方へ飛び散る",
         .en = "Every slam scatters six stones that hunt as returned shots"},
    [TEXT_OUGI_WALKING_TYPHOON_NAME] = {.ja = "歩む颱風", .en = "Walking Typhoon"},
    [TEXT_OUGI_WALKING_TYPHOON_EFFECT] = {.ja = "渦印が筆先を追って歩き、持続が倍になる",
                                          .en =
                                              "Cyclones follow your brush and last twice as long"},
    [TEXT_OUGI_SELFLESS_STATE_NAME] = {.ja = "無我の境", .en = "Selfless State"},
    [TEXT_OUGI_SELFLESS_STATE_EFFECT] = {.ja = "墨昇華の間、敵と敵弾の動きが三割遅くなる",
                                         .en = "During Ink Surge, foes and shots move 30% slower"},
    [TEXT_OUGI_INK_DRAGON_NAME] = {.ja = "墨龍", .en = "Ink Dragon"},
    [TEXT_OUGI_INK_DRAGON_EFFECT] = {.ja = "墨玉を十二個拾うたび、墨の龍が敵の群れを喰らい抜ける",
                                     .en = "Every 12 orbs, an ink dragon tears through the horde"},
    [TEXT_OMEN_CALM_NAME] = {.ja = "凪", .en = "Calm"},
    [TEXT_OMEN_CALM_COST] = {.ja = "何も起こらない", .en = "Nothing stirs"},
    [TEXT_OMEN_NIGHT_PARADE_NAME] = {.ja = "百鬼", .en = "Night Parade"},
    [TEXT_OMEN_NIGHT_PARADE_COST] = {.ja = "敵の数が五割増し、湧きも速まる",
                                     .en = "Half again as many foes, arriving faster"},
    [TEXT_OMEN_DARKNESS_NAME] = {.ja = "宵闇", .en = "Darkness"},
    [TEXT_OMEN_DARKNESS_COST] = {.ja = "闇が戦場を覆い、墨と火だけが照らす",
                                 .en = "Darkness falls; only ink and fire give light"},
    [TEXT_OMEN_WILD_WIND_NAME] = {.ja = "荒風", .en = "Wild Wind"},
    [TEXT_OMEN_WILD_WIND_COST] = {.ja = "荒風が吹き続け、時おり向きを変える",
                                  .en = "A wild wind blows and keeps shifting"},
    [TEXT_OMEN_DRY_INK_NAME] = {.ja = "墨涸れ", .en = "Dry Ink"},
    [TEXT_OMEN_DRY_INK_COST] = {.ja = "硯の墨の戻りが半分になる",
                                .en = "Your inkstone refills at half speed"},
    [TEXT_OMEN_ELITE_HUNT_NAME] = {.ja = "精鋭", .en = "Elite Hunt"},
    [TEXT_OMEN_ELITE_HUNT_COST] = {.ja = "精鋭の妖が次々と現れる",
                                   .en = "Elite yokai come one after another"},
    [TEXT_OMEN_BLOOD_MOON_NAME] = {.ja = "紅月", .en = "Blood Moon"},
    [TEXT_OMEN_BLOOD_MOON_COST] = {.ja = "敵の攻めが激しくなり、弾も速まる",
                                   .en = "Foes attack harder and their shots fly faster"},
    [TEXT_BOON_NONE] = {.ja = "恵みなし", .en = "No boon"},
    [TEXT_BOON_DOUBLE_PICK] = {.ja = "次の報酬で札を二枚取れる",
                               .en = "Take two cards from the next reward"},
    [TEXT_BOON_GOLD_CARD] = {.ja = "次の報酬に二段上がる金札が出る",
                             .en = "The next reward holds a two-level gold card"},
    [TEXT_BOON_HEAL] = {.ja = "祓えば社が二つ癒える",
                        .en = "Clear the wave to heal the shrine by 2"},
    [TEXT_BOON_CRYSTALS] = {.ja = "祓えば墨晶を十五得る",
                            .en = "Clear the wave for 15 ink crystals"},
    [TEXT_BOON_INK_MAX] = {.ja = "祓えばこの旅の墨上限 +12",
                           .en = "Clear the wave for +12 max ink this run"},
    [TEXT_FORMATION_ARROW_WALL] = {.ja = "弓衾", .en = "Arrow Wall"},
    [TEXT_FORMATION_PINCER] = {.ja = "挟撃", .en = "Pincer"},
    [TEXT_FORMATION_SPIRIT_RIVER] = {.ja = "魂流し", .en = "Spirit River"},
    [TEXT_FORMATION_DARUMA_MARCH] = {.ja = "達磨行列", .en = "Daruma March"},
    [TEXT_FORMATION_CHARGE] = {.ja = "突貫", .en = "Headlong Charge"},
    [TEXT_FORMATION_ELEMENT_RING] = {.ja = "火雷の環", .en = "Ring of Fire and Storm"},
    [TEXT_RANK_0_NAME] = {.ja = "無位", .en = "Unranked"},
    [TEXT_RANK_0_DESC] = {.ja = "素のままの百鬼夜行", .en = "The night parade as it is"},
    [TEXT_RANK_1_NAME] = {.ja = "矢風", .en = "Swift Shots"},
    [TEXT_RANK_1_DESC] = {.ja = "敵弾が二割速くなる", .en = "Enemy shots fly 20% faster"},
    [TEXT_RANK_2_NAME] = {.ja = "主威", .en = "Mighty Lords"},
    [TEXT_RANK_2_DESC] = {.ja = "主の体力が二割増す", .en = "Bosses have 20% more HP"},
    [TEXT_RANK_3_NAME] = {.ja = "精鋭", .en = "Early Elites"},
    [TEXT_RANK_3_DESC] = {.ja = "第一幕から精鋭が現れる", .en = "Elites appear from Act 1"},
    [TEXT_RANK_4_NAME] = {.ja = "乾墨", .en = "Drying Ink"},
    [TEXT_RANK_4_DESC] = {.ja = "硯の墨の戻りが二割五分遅い", .en = "Ink refills 25% slower"},
    [TEXT_RANK_5_NAME] = {.ja = "薄氷", .en = "Thin Ice"},
    [TEXT_RANK_5_DESC] = {.ja = "社の最大体力が三つ減る", .en = "The shrine has 3 less max HP"},
    [TEXT_RANK_6_NAME] = {.ja = "速射", .en = "Quick Hands"},
    [TEXT_RANK_6_DESC] = {.ja = "敵の攻めが二割速まり、弾もさらに速い",
                          .en = "Foes attack 20% sooner and shots fly faster still"},
    [TEXT_RANK_7_NAME] = {.ja = "群勢", .en = "Swelling Horde"},
    [TEXT_RANK_7_DESC] = {.ja = "群れが三体厚くなり、湧きも速まる",
                          .en = "Three more foes at once, arriving faster"},
    [TEXT_RANK_8_NAME] = {.ja = "堅守", .en = "Hardened"},
    [TEXT_RANK_8_DESC] = {.ja = "敵の体力が三割五分増す", .en = "Foes have 35% more HP"},
    [TEXT_RANK_9_NAME] = {.ja = "猛主", .en = "Raging Lords"},
    [TEXT_RANK_9_DESC] = {.ja = "主の攻めが速まり、体力もさらに増す",
                          .en = "Bosses attack faster and are tougher still"},
    [TEXT_RANK_10_NAME] = {.ja = "無明", .en = "No Calm"},
    [TEXT_RANK_10_DESC] = {.ja = "凶兆から凪が消え、祓っても社はほとんど癒えない",
                           .en = "No Calm omens, and clears barely mend the shrine"},
    [TEXT_CALLOUT_ENSO] = {.ja = "円相封じ ×", .en = "Enso Seal x"},
    [TEXT_CALLOUT_JUST] = {.ja = "見切り！", .en = "Just!"},
    [TEXT_CALLOUT_TORII] = {.ja = "神域加護", .en = "Blessed"},
    [TEXT_CALLOUT_SHISHIODOSHI] = {.ja = "鹿威し", .en = "Shishi-odoshi"},
    [TEXT_CALLOUT_TRINITY] = {.ja = "三柱結界！", .en = "Pillar Trinity!"},
    [TEXT_CALLOUT_TREASURE] = {.ja = "大当たり！", .en = "Jackpot!"},
    [TEXT_CALLOUT_TREASURE_ESCAPED] = {.ja = "逃げられた…", .en = "It got away..."},
    [TEXT_CALLOUT_LAYER] = {.ja = "達磨落とし！", .en = "Layer Out!"},
    [TEXT_CALLOUT_GUARD] = {.ja = "鏡返し", .en = "Reflected"},
    [TEXT_CALLOUT_BLAST] = {.ja = "爆ぜた！", .en = "Kaboom!"},
    [TEXT_OUGI_LABEL] = {.ja = "奥義", .en = "Secret Art"},
    [TEXT_OMEN_TITLE] = {.ja = "凶兆 — 次の波の試練を選べ", .en = "Omen - choose the next trial"},
    [TEXT_REWARD_GOLD_LABEL] = {.ja = "金札・二段上がる", .en = "Gold card: +2 levels"},
    [TEXT_SHOP_UPG_START_CARD_NAME] = {.ja = "初手の札", .en = "Opening Card"},
    [TEXT_SHOP_UPG_START_CARD_DESC] = {.ja = "出陣時、奥義の片割れを一枚 / 二枚とも授かる",
                                       .en = "Open with one half / both halves of a Secret Art"},
    [TEXT_LOBBY_DAILY] = {.ja = "日替わりの巻", .en = "Daily Scroll"},
    [TEXT_LOBBY_GOALS] = {.ja = "願掛け", .en = "Vows"},
    [TEXT_LOBBY_BADGE_NEW] = {.ja = "未挑戦", .en = "NEW"},
    [TEXT_LOBBY_BADGE_BUY] = {.ja = "買える", .en = "BUY"},
    [TEXT_RANK_LABEL] = {.ja = "位階", .en = "Rank"},
    [TEXT_RANK_STACK] = {.ja = "下の位階の条件もすべて重なる",
                         .en = "Every lower rank's hardship applies too"},
    [TEXT_RANK_LOCKED] = {.ja = "位階{0}を踏破すると次が開く",
                          .en = "Clear rank {0} to open the next"},
    [TEXT_RANK_ALL_OPEN] = {.ja = "すべての位階が開いている", .en = "Every rank is open"},
    [TEXT_RANK_PAYOUT] = {.ja = "点 ×{0}　墨晶 ×{1}", .en = "Score x{0}  Crystals x{1}"},
    [TEXT_RANK_MERCY] = {.ja = "里人の祈り　社 +{0}", .en = "Villagers' prayer: Shrine +{0}"},
    [TEXT_BRUSH_BEST] = {.ja = "最高 {0}", .en = "Best {0}"},
    [TEXT_BRUSH_RANK_CLEARED] = {.ja = "位階{0}踏破", .en = "Rank {0} cleared"},
    [TEXT_BRUSH_NOT_CLEARED] = {.ja = "未踏破", .en = "Not cleared"},
    [TEXT_DAILY_TITLE] = {.ja = "日替わりの巻", .en = "The Daily Scroll"},
    [TEXT_DAILY_DATE] = {.ja = "{0}年{1}月{2}日", .en = "{0}-{1}-{2}"},
    [TEXT_DAILY_RULE_SAME] =
        {.ja = "今日の巻は、誰が開いても同じ。筆も位階も決まっている。",
         .en = "Today's scroll is the same for everyone, brush and rank included."},
    [TEXT_DAILY_RULE_BARE] = {.ja = "墨庵の恒久強化は効かない。大遺物はすべて現れる。",
                              .en = "Bokuan upgrades do not apply here. Every relic can appear."},
    [TEXT_DAILY_RULE_BEST] = {.ja = "何度でも挑める。その日の最高点だけが残る。",
                              .en = "Try as often as you like. Only the day's best score is kept."},
    [TEXT_DAILY_BRUSH] = {.ja = "今日の筆", .en = "Today's brush"},
    [TEXT_DAILY_RANK] = {.ja = "今日の位階", .en = "Today's rank"},
    [TEXT_DAILY_BEST] = {.ja = "今日の最高点", .en = "Today's best"},
    [TEXT_DAILY_NONE] = {.ja = "まだ記録なし", .en = "No record yet"},
    [TEXT_DAILY_TRIES] = {.ja = "今日の挑戦 {0} 回", .en = "{0} tries today"},
    [TEXT_DAILY_DAYS] = {.ja = "通算 {0} 日", .en = "{0} days in total"},
    [TEXT_DAILY_START] = {.ja = "巻を開く [Enter]", .en = "Open the Scroll [Enter]"},
    [TEXT_GOALS_TITLE] = {.ja = "願掛け", .en = "Vows"},
    [TEXT_GOALS_HINT] = {.ja = "叶えた願は、ラン終了時に墨晶となって返る　Esc で戻る",
                         .en = "Fulfilled vows pay ink crystals when the run ends  Esc: Back"},
    [TEXT_GOALS_COUNT] = {.ja = "成就 {0} / {1}", .en = "{0} of {1} fulfilled"},
    [TEXT_GOALS_DONE] = {.ja = "成就", .en = "Done"},
    [TEXT_GOALS_MISSING_YOKAI] = {.ja = "まだ祓っていない妖: ", .en = "Not yet slain: "},
    [TEXT_GOALS_MISSING_OUGI] = {.ja = "まだ会得していない奥義: ", .en = "Not yet learned: "},
    [TEXT_GOALS_MISSING_OMEN] = {.ja = "まだ受けていない凶兆: ", .en = "Not yet taken: "},
    [TEXT_LIST_SEPARATOR] = {.ja = "・", .en = ", "},
    [TEXT_GOAL_CAT_FIRST_STEPS] = {.ja = "初めの一歩", .en = "First Steps"},
    [TEXT_GOAL_CAT_MASTERY] = {.ja = "技の極み", .en = "Mastery"},
    [TEXT_GOAL_CAT_DISCOVERY] = {.ja = "見聞", .en = "Discovery"},
    [TEXT_GOAL_CAT_DEVOTION] = {.ja = "積み重ね", .en = "Devotion"},
    [TEXT_GOAL_FIRST_RUN_NAME] = {.ja = "初陣", .en = "First Sortie"},
    [TEXT_GOAL_FIRST_RUN_DESC] = {.ja = "出陣を一度終える", .en = "Finish one run"},
    [TEXT_GOAL_FIRST_ENSO_NAME] = {.ja = "一筆の円", .en = "One Unbroken Line"},
    [TEXT_GOAL_FIRST_ENSO_DESC] = {.ja = "円相封印を一度決める", .en = "Close one Enso Seal"},
    [TEXT_GOAL_FIRST_JUST_NAME] = {.ja = "見切りの眼", .en = "Steady Eyes"},
    [TEXT_GOAL_FIRST_JUST_DESC] = {.ja = "見切りを一度決める", .en = "Land one Just Deflect"},
    [TEXT_GOAL_ACT1_NAME] = {.ja = "一の幕", .en = "First Curtain"},
    [TEXT_GOAL_ACT1_DESC] = {.ja = "第一幕を祓う", .en = "Clear Act 1"},
    [TEXT_GOAL_ACT2_NAME] = {.ja = "二の幕", .en = "Second Curtain"},
    [TEXT_GOAL_ACT2_DESC] = {.ja = "第二幕を祓う", .en = "Clear Act 2"},
    [TEXT_GOAL_CLEAR_NAME] = {.ja = "夜明け", .en = "Daybreak"},
    [TEXT_GOAL_CLEAR_DESC] = {.ja = "三つの幕をすべて祓う", .en = "Clear all three acts"},
    [TEXT_GOAL_ENSO_FIVE_NAME] = {.ja = "五体封じ", .en = "Five at Once"},
    [TEXT_GOAL_ENSO_FIVE_DESC] = {.ja = "一つの円相で五体を封じる",
                                  .en = "Seal 5 foes in one loop"},
    [TEXT_GOAL_JUST_RUN_NAME] = {.ja = "紙一重", .en = "Paper-Thin"},
    [TEXT_GOAL_JUST_RUN_DESC] = {.ja = "一度の出陣で見切り四十回",
                                 .en = "40 Just Deflects in one run"},
    [TEXT_GOAL_DARUMA_NAME] = {.ja = "達磨落とし", .en = "Layer by Layer"},
    [TEXT_GOAL_DARUMA_DESC] = {.ja = "一度の出陣で達磨の段を五つ抜く",
                               .en = "Pop 5 Daruma layers in one run"},
    [TEXT_GOAL_FLAWLESS_NAME] = {.ja = "無傷の波", .en = "Untouched"},
    [TEXT_GOAL_FLAWLESS_DESC] = {.ja = "一度の出陣で無傷の波を四つ",
                                 .en = "4 waves unhurt in one run"},
    [TEXT_GOAL_CHAIN_NAME] = {.ja = "二十連殺", .en = "Twenty Strokes"},
    [TEXT_GOAL_CHAIN_DESC] = {.ja = "連殺を二十まで繋ぐ", .en = "Reach a chain of 20"},
    [TEXT_GOAL_CATACLYSM_NAME] = {.ja = "三元開眼", .en = "Three as One"},
    [TEXT_GOAL_CATACLYSM_DESC] = {.ja = "一度の出陣で三元共鳴を五回",
                                  .en = "5 Cataclysms in one run"},
    [TEXT_GOAL_TREASURE_NAME] = {.ja = "狸の腹づもり", .en = "The Tanuki's Purse"},
    [TEXT_GOAL_TREASURE_DESC] = {.ja = "宝狸を一度仕留める", .en = "Catch a Treasure Tanuki"},
    [TEXT_GOAL_YOKAI_SOME_NAME] = {.ja = "妖怪通", .en = "Yokai Scholar"},
    [TEXT_GOAL_YOKAI_SOME_DESC] = {.ja = "十二種の妖を祓う", .en = "Slay 12 kinds of yokai"},
    [TEXT_GOAL_YOKAI_ALL_NAME] = {.ja = "百鬼図鑑", .en = "The Full Parade"},
    [TEXT_GOAL_YOKAI_ALL_DESC] = {.ja = "すべての妖を祓う", .en = "Slay every kind of yokai"},
    [TEXT_GOAL_OUGI_FIRST_NAME] = {.ja = "奥義開眼", .en = "First Secret"},
    [TEXT_GOAL_OUGI_FIRST_DESC] = {.ja = "奥義を一つ会得する", .en = "Learn one Secret Art"},
    [TEXT_GOAL_OUGI_ALL_NAME] = {.ja = "奥義皆伝", .en = "Master of Arts"},
    [TEXT_GOAL_OUGI_ALL_DESC] = {.ja = "八つの奥義をすべて会得する",
                                 .en = "Learn all 8 Secret Arts"},
    [TEXT_GOAL_OMEN_ALL_NAME] = {.ja = "凶兆読み", .en = "Omen Reader"},
    [TEXT_GOAL_OMEN_ALL_DESC] = {.ja = "六つの凶兆をすべて受ける", .en = "Take on all 6 omens"},
    [TEXT_GOAL_KILLS_NAME] = {.ja = "千鬼斬り", .en = "A Thousand Foes"},
    [TEXT_GOAL_KILLS_DESC] = {.ja = "通算で千体を祓う", .en = "Slay 1000 foes in total"},
    [TEXT_GOAL_SEALED_NAME] = {.ja = "封じの手", .en = "Sealing Hand"},
    [TEXT_GOAL_SEALED_DESC] = {.ja = "円相で通算三百体を封じる", .en = "Seal 300 foes in total"},
    [TEXT_GOAL_THREE_BRUSHES_NAME] = {.ja = "三筆", .en = "Three Brushes"},
    [TEXT_GOAL_THREE_BRUSHES_DESC] = {.ja = "三本の筆すべてで夜明けを迎える",
                                      .en = "Clear with all three brushes"},
    [TEXT_GOAL_RANK_FIVE_NAME] = {.ja = "五位の筆", .en = "Fifth Rank"},
    [TEXT_GOAL_RANK_FIVE_DESC] = {.ja = "位階五を踏破する", .en = "Clear rank 5"},
    [TEXT_GOAL_RANK_TEN_NAME] = {.ja = "無明を越えて", .en = "Beyond the Dark"},
    [TEXT_GOAL_RANK_TEN_DESC] = {.ja = "位階十を踏破する", .en = "Clear rank 10"},
    [TEXT_GOAL_DAILY_NAME] = {.ja = "日参", .en = "Daily Pilgrim"},
    [TEXT_GOAL_DAILY_DESC] = {.ja = "日替わりの巻に七日挑む",
                              .en = "Play the Daily Scroll on 7 days"},
    [TEXT_TOAST_GOAL] = {.ja = "願成就", .en = "Vow fulfilled"},
    [TEXT_TOAST_NEXT] = {.ja = "次の願　{0}　{1}/{2}", .en = "Next: {0}  {1}/{2}"},
    [TEXT_TOAST_START_CARD] = {.ja = "初手の札", .en = "Opening Card"},
    [TEXT_CRYSTALS_PLUS] = {.ja = "墨晶 +{0}", .en = "+{0} Cr"},
    [TEXT_HUD_OMEN_TAG] = {.ja = "凶兆", .en = "Omen"},
    [TEXT_HUD_RANK_TAG] = {.ja = "位", .en = "R"},
    [TEXT_HUD_DAILY_TAG] = {.ja = "日替", .en = "Daily"},
    [TEXT_HUD_TREASURE_LEFT] = {.ja = "宝狸　あと {0} 秒", .en = "Tanuki leaves in {0}s"},
    [TEXT_HUD_RETRY_NOW] = {.ja = "[R] ですぐ再出陣", .en = "[R] Retry now"},
    [TEXT_REWARD_PICKS_LEFT] = {.ja = "あと {0} 枚取れる", .en = "{0} picks left"},
    [TEXT_REWARD_OUGI_TOWARD] = {.ja = "奥義『{0}』まで", .en = "Secret Art: {0}"},
    [TEXT_REWARD_OUGI_LEFT] = {.ja = "あと {0}", .en = "Still needs {0}"},
    [TEXT_REWARD_OUGI_OPENS] = {.ja = "奥義『{0}』が開く！", .en = "Opens {0}!"},
    [TEXT_REWARD_OUGI_SEED] = {.ja = "奥義『{0}』の片割れ", .en = "Half of {0}"},
    [TEXT_REWARD_OUGI_PAIR] = {.ja = "対の札は {0}", .en = "Pairs with {0}"},
    [TEXT_REWARD_THIS_CARD] = {.ja = "この札", .en = "this card"},
    [TEXT_REWARD_OUGI_LEARN] = {.ja = "対の札が極まり、ここに開眼",
                                .en = "Two mastered cards become one Art"},
    [TEXT_OMEN_HARDSHIP] = {.ja = "試練", .en = "Hardship"},
    [TEXT_OMEN_BOON] = {.ja = "恵み", .en = "Boon"},
    [TEXT_OMEN_HINT] = {.ja = "1〜3 またはクリックで選択　「凪」なら静かに進む",
                        .en = "Press 1-3 or click to pick. Calm keeps things as they are"},
    [TEXT_PAUSE_OUGI_PATH] = {.ja = "奥義への道", .en = "Toward a Secret Art"},
    [TEXT_RESULT_GOALS_HDR] = {.ja = "叶った願", .en = "Vows Fulfilled"},
    [TEXT_RESULT_NEAR_HDR] = {.ja = "あと少し", .en = "Almost There"},
    [TEXT_RESULT_ALL_GOALS] = {.ja = "すべての願が叶った", .en = "Every vow is fulfilled"},
    [TEXT_RESULT_NEW_RECORD] = {.ja = "新記録", .en = "NEW BEST"},
    [TEXT_RESULT_RANK_OPENED] = {.ja = "位階{0}「{1}」が開いた", .en = "Rank {0} opened: {1}"},
    [TEXT_RESULT_RETRY_NOW] = {.ja = "再出陣 [R]", .en = "Play Again [R]"},
    [TEXT_RESULT_NEXT_RANK] = {.ja = "位階{0}へ挑む [R]", .en = "Try Rank {0} [R]"},
    [TEXT_RESULT_DAILY_AGAIN] = {.ja = "もう一度 [R]", .en = "Try Again [R]"},
    [TEXT_RESULT_CRYSTAL_RANK] = {.ja = "位階", .en = "Rank"},
    [TEXT_RESULT_CRYSTAL_GOALS] = {.ja = "願掛け", .en = "Vows"},
    [TEXT_RESULT_SHOP_NEXT] = {.ja = "墨庵『{0}』まで　あと {1} 墨晶",
                               .en = "{1} Cr until {0} at Bokuan"},
    [TEXT_RESULT_SHOP_READY] = {.ja = "墨庵で {0} 品が買える",
                                .en = "{0} items within reach at Bokuan"},
    [TEXT_RESULT_FEATS_HDR] = {.ja = "技の記録", .en = "Feats"},
    [TEXT_RESULT_FEAT_ENSO] = {.ja = "円相", .en = "Enso Seals"},
    [TEXT_RESULT_FEAT_BEST_SEAL] = {.ja = "最多封じ", .en = "Best Seal"},
    [TEXT_RESULT_FEAT_JUST] = {.ja = "見切り", .en = "Just Deflects"},
    [TEXT_RESULT_FEAT_FLAWLESS] = {.ja = "無傷の波", .en = "Unhurt Waves"},
    [TEXT_GUIDE_S6_TITLE] = {.ja = "円相と見切り — 囲んで封じ、引き付けて返せ",
                             .en = "Enso & Just Deflect - Surround and Time It"},
    [TEXT_GUIDE_S6_H1] = {.ja = "一筆で敵を囲むと「円相封印」",
                          .en = "Close a Loop Around Foes: Enso Seal"},
    [TEXT_GUIDE_S6_B1] = {.ja = "左ドラッグの線で敵や敵弾をぐるりと囲んで閉じると、中の敵に一斉にダ"
                                "メージ。敵弾は返し弾になる。",
                          .en = "Draw one stroke all the way around foes or shots. Foes inside "
                                "take damage and enemy shots turn on their owners."},
    [TEXT_GUIDE_S6_H2] = {.ja = "多く囲むほど、輪が小さいほど強い",
                          .en = "More Foes, Tighter Loop, Harder Hit"},
    [TEXT_GUIDE_S6_B2] = {.ja = "三体以上なら大技になる。大きな輪は楽だが弱い。社ごと囲む輪は、三体"
                                "以上を捕らえたときだけ成る。",
                          .en = "Three or more make a real blow. Wide loops are easy but weak, and "
                                "one around the shrine works only on three or more."},
    [TEXT_GUIDE_S6_H3] = {.ja = "社のそばで弾を返すと「見切り」",
                          .en = "Deflect Close to the Shrine: Just!"},
    [TEXT_GUIDE_S6_B3] =
        {.ja = "社を囲む輪の内まで引き付けて返すと、威力が倍になる。墨と連殺の猶予も戻る。",
         .en = "Let a shot enter the ring around the shrine, then turn it for double power, ink "
               "and extra chain time."},
    [TEXT_GUIDE_S6_TIP] = {.ja = "筆先のそばの小さな円が閉じていれば、円相を使える合図。",
                           .en =
                               "When the small circle beside your brush is whole, Enso is ready."},
    [TEXT_GUIDE_D6_LOOP] = {.ja = "一筆で囲む", .en = "One stroke"},
    [TEXT_GUIDE_D6_SEAL] = {.ja = "まとめて封印", .en = "All sealed"},
    [TEXT_GUIDE_D6_RING] = {.ja = "見切りの輪", .en = "Just ring"},
    [TEXT_GUIDE_D6_DOUBLE] = {.ja = "威力 ×2・墨回復", .en = "Power x2 + ink"},
    [TEXT_GUIDE_S7_TITLE] = {.ja = "凶兆と奥義 — 賭けて、組み上げろ",
                             .en = "Omens & Secret Arts - Gamble and Build"},
    [TEXT_GUIDE_S7_H1] = {.ja = "凶兆は、試練と恵みの取引",
                          .en = "Omens Trade Hardship for a Boon"},
    [TEXT_GUIDE_S7_B1] = {.ja = "波の前に三つの兆しから一つを選ぶ。黒い欄が試練、金の欄が恵み。「凪"
                                "」を選べば何も起こらない。",
                          .en = "Before some waves, pick one of three signs. The dark box is the "
                                "hardship, the gold box the boon. Calm changes nothing."},
    [TEXT_GUIDE_S7_H2] = {.ja = "奥義は、対の札をともに Lv2 へ",
                          .en = "Secret Arts: Bring Two Cards to Lv2"},
    [TEXT_GUIDE_S7_B2] = {.ja = "札の下に、奥義の名と対の札が書いてある。二枚とも Lv2 "
                                "になると、次の報酬に奥義が必ず現れる。",
                          .en = "Cards name their Art and partner. Once both reach Lv2, the next "
                                "reward always offers that Secret Art."},
    [TEXT_GUIDE_S7_H3] = {.ja = "金札は一度に二段上がる", .en = "Gold Cards Rise Two Levels"},
    [TEXT_GUIDE_S7_B3] =
        {.ja = "凶兆「精鋭」の恵みで必ず出る。ふだんの報酬にも、まれに混ざる。",
         .en = "The Elite Hunt omen promises one, and now and then a normal reward hides one."},
    [TEXT_GUIDE_S7_TIP] =
        {.ja = "迷ったら対の札を揃えよう。一時停止の画面で、奥義までの道のりを確かめられる。",
         .en = "When unsure, complete a pair. The pause screen shows how far each Secret Art is."},
};

const char *text_get(TextId id, bool use_ja)
{
    if ((unsigned)id >= (unsigned)TEXT_COUNT) {
        return "";
    }
    return use_ja ? k_text_table[id].ja : k_text_table[id].en;
}

TextId text_enemy_name(EnemyDefId id)
{
    switch (id) {
    case ENEMY_ARCHER:
        return TEXT_ENEMY_ARCHER_NAME;
    case ENEMY_LANTERN_FIRE:
        return TEXT_ENEMY_LANTERN_FIRE_NAME;
    case ENEMY_UMBRELLA:
        return TEXT_ENEMY_UMBRELLA_NAME;
    case ENEMY_BOSS_TENGU:
        return TEXT_ENEMY_BOSS_TENGU_NAME;
    case ENEMY_LANTERN_STORM:
        return TEXT_ENEMY_LANTERN_STORM_NAME;
    case ENEMY_KAMAITACHI:
        return TEXT_ENEMY_KAMAITACHI_NAME;
    case ENEMY_STONE_ONI:
        return TEXT_ENEMY_STONE_ONI_NAME;
    case ENEMY_INK_LEECH:
        return TEXT_ENEMY_INK_LEECH_NAME;
    case ENEMY_BOSS_NUE:
        return TEXT_ENEMY_BOSS_NUE_NAME;
    case ENEMY_BOSS_RYU:
        return TEXT_ENEMY_BOSS_RYU_NAME;
    case ENEMY_OFUDA_FOX:
        return TEXT_ENEMY_OFUDA_FOX_NAME;
    case ENEMY_BOSS_RYU_ORB:
        return TEXT_ENEMY_BOSS_RYU_ORB_NAME;
    case ENEMY_SHADOW_DASHER:
        return TEXT_ENEMY_SHADOW_DASHER_NAME;
    case ENEMY_IRON_DIVER:
        return TEXT_ENEMY_IRON_DIVER_NAME;
    case ENEMY_HITODAMA:
        return TEXT_ENEMY_HITODAMA_NAME;
    case ENEMY_HOROKU:
        return TEXT_ENEMY_HOROKU_NAME;
    case ENEMY_TANUKI:
        return TEXT_ENEMY_TANUKI_NAME;
    case ENEMY_DARUMA:
        return TEXT_ENEMY_DARUMA_NAME;
    case ENEMY_MIRROR:
        return TEXT_ENEMY_MIRROR_NAME;
    case ENEMY_NURIKABE:
        return TEXT_ENEMY_NURIKABE_NAME;
    default:
        return TEXT_NONE;
    }
}

TextId text_enemy_intro(EnemyDefId id)
{
    switch (id) {
    case ENEMY_ARCHER:
        return TEXT_ENEMY_ARCHER_INTRO;
    case ENEMY_LANTERN_FIRE:
        return TEXT_ENEMY_LANTERN_FIRE_INTRO;
    case ENEMY_UMBRELLA:
        return TEXT_ENEMY_UMBRELLA_INTRO;
    case ENEMY_BOSS_TENGU:
        return TEXT_ENEMY_BOSS_TENGU_INTRO;
    case ENEMY_LANTERN_STORM:
        return TEXT_ENEMY_LANTERN_STORM_INTRO;
    case ENEMY_KAMAITACHI:
        return TEXT_ENEMY_KAMAITACHI_INTRO;
    case ENEMY_STONE_ONI:
        return TEXT_ENEMY_STONE_ONI_INTRO;
    case ENEMY_INK_LEECH:
        return TEXT_ENEMY_INK_LEECH_INTRO;
    case ENEMY_BOSS_NUE:
        return TEXT_ENEMY_BOSS_NUE_INTRO;
    case ENEMY_BOSS_RYU:
        return TEXT_ENEMY_BOSS_RYU_INTRO;
    case ENEMY_OFUDA_FOX:
        return TEXT_ENEMY_OFUDA_FOX_INTRO;
    case ENEMY_BOSS_RYU_ORB:
        return TEXT_ENEMY_BOSS_RYU_ORB_INTRO;
    case ENEMY_SHADOW_DASHER:
        return TEXT_ENEMY_SHADOW_DASHER_INTRO;
    case ENEMY_IRON_DIVER:
        return TEXT_ENEMY_IRON_DIVER_INTRO;
    case ENEMY_HITODAMA:
        return TEXT_ENEMY_HITODAMA_INTRO;
    case ENEMY_HOROKU:
        return TEXT_ENEMY_HOROKU_INTRO;
    case ENEMY_TANUKI:
        return TEXT_ENEMY_TANUKI_INTRO;
    case ENEMY_DARUMA:
        return TEXT_ENEMY_DARUMA_INTRO;
    case ENEMY_MIRROR:
        return TEXT_ENEMY_MIRROR_INTRO;
    case ENEMY_NURIKABE:
        return TEXT_ENEMY_NURIKABE_INTRO;
    default:
        return TEXT_NONE;
    }
}

TextId text_boss_epithet(EnemyDefId id)
{
    switch (id) {
    case ENEMY_BOSS_TENGU:
        return TEXT_BOSS_TENGU_EPITHET;
    case ENEMY_BOSS_NUE:
        return TEXT_BOSS_NUE_EPITHET;
    case ENEMY_BOSS_RYU:
        return TEXT_BOSS_RYU_EPITHET;
    default:
        return TEXT_NONE;
    }
}

TextId text_boss_lore(EnemyDefId id, bool intruder)
{
    if (intruder) {
        return TEXT_BOSS_INTRUDER_LORE;
    }
    switch (id) {
    case ENEMY_BOSS_TENGU:
        return TEXT_BOSS_TENGU_LORE;
    case ENEMY_BOSS_NUE:
        return TEXT_BOSS_NUE_LORE;
    case ENEMY_BOSS_RYU:
        return TEXT_BOSS_RYU_LORE;
    default:
        return TEXT_NONE;
    }
}

TextId text_act_lore(int act_index)
{
    if (act_index < 0) {
        return TEXT_NONE;
    }
    if (act_index >= GAME_MAIN_ACT_COUNT) {
        return TEXT_ENDLESS_LORE;
    }
    switch (act_index) {
    case 0:
        return TEXT_ACT1_LORE;
    case 1:
        return TEXT_ACT2_LORE;
    case 2:
        return TEXT_ACT3_LORE;
    default:
        return TEXT_NONE;
    }
}

TextId text_boss_cue(VfxBossCue cue)
{
    switch (cue) {
    case VFX_BOSS_CUE_TENGU_P1:
        return TEXT_BOSS_CUE_TENGU_P1;
    case VFX_BOSS_CUE_TENGU_P2:
        return TEXT_BOSS_CUE_TENGU_P2;
    case VFX_BOSS_CUE_NUE_MOVING:
        return TEXT_BOSS_CUE_NUE_MOVING;
    case VFX_BOSS_CUE_NUE_GROUNDED:
        return TEXT_BOSS_CUE_NUE_GROUNDED;
    case VFX_BOSS_CUE_RYU_P1:
        return TEXT_BOSS_CUE_RYU_P1;
    case VFX_BOSS_CUE_RYU_P2:
        return TEXT_BOSS_CUE_RYU_P2;
    case VFX_BOSS_CUE_RYU_P3:
        return TEXT_BOSS_CUE_RYU_P3;
    case VFX_BOSS_CUE_RYU_FLINCH:
        return TEXT_BOSS_CUE_RYU_FLINCH;
    case VFX_BOSS_CUE_BREAK:
        return TEXT_BOSS_CUE_BREAK;
    case VFX_BOSS_CUE_VORTEX_CLASH:
        return TEXT_BOSS_CUE_VORTEX_CLASH;
    case VFX_BOSS_CUE_TENGU_FEATHER:
        return TEXT_BOSS_CUE_TENGU_FEATHER;
    case VFX_BOSS_CUE_RYU_LIGHTNING_ROD:
        return TEXT_BOSS_CUE_RYU_LIGHTNING_ROD;
    default:
        return TEXT_NONE;
    }
}

TextId text_upgrade_name(UpgradeId id)
{
    if ((unsigned)id >= (unsigned)UPG_COUNT) {
        return TEXT_NONE;
    }
    return (TextId)(TEXT_UPG_EMBER_TIP_NAME + (int)id * 4);
}

TextId text_upgrade_effect(UpgradeId id, int level)
{
    if ((unsigned)id >= (unsigned)UPG_COUNT || level < 1 || level > 3) {
        return TEXT_NONE;
    }
    return (TextId)(TEXT_UPG_EMBER_TIP_NAME + (int)id * 4 + level);
}

TextId text_axis_name(UpgradeAxis axis)
{
    switch (axis) {
    case AXIS_BLAZE:
        return TEXT_AXIS_BLAZE;
    case AXIS_THUNDER:
        return TEXT_AXIS_THUNDER;
    case AXIS_GALE:
        return TEXT_AXIS_GALE;
    case AXIS_INKWAY:
        return TEXT_AXIS_INKWAY;
    case AXIS_COMMON:
        return TEXT_AXIS_COMMON;
    default:
        return TEXT_NONE;
    }
}

TextId text_act_title(int act_index)
{
    switch (act_index) {
    case 0:
        return TEXT_ACT1_TITLE;
    case 1:
        return TEXT_ACT2_TITLE;
    case 2:
        return TEXT_ACT3_TITLE;
    default:
        return TEXT_NONE;
    }
}

TextId text_act_short(int act_index)
{
    switch (act_index) {
    case 0:
        return TEXT_ACT1_SHORT;
    case 1:
        return TEXT_ACT2_SHORT;
    case 2:
        return TEXT_ACT3_SHORT;
    default:
        return TEXT_NONE;
    }
}

TextId text_act_subtitle(int act_index)
{
    switch (act_index) {
    case 0:
        return TEXT_ACT1_SUBTITLE;
    case 1:
        return TEXT_ACT2_SUBTITLE;
    case 2:
        return TEXT_ACT3_SUBTITLE;
    default:
        return TEXT_NONE;
    }
}

TextId text_act_trait(int act_index)
{
    switch (act_index) {
    case 0:
        return TEXT_ACT1_TRAIT;
    case 1:
        return TEXT_ACT2_TRAIT;
    case 2:
        return TEXT_ACT3_TRAIT;
    default:
        return TEXT_NONE;
    }
}

TextId text_act_desc(int act_index)
{
    switch (act_index) {
    case 0:
        return TEXT_ACT1_DESC;
    case 1:
        return TEXT_ACT2_DESC;
    case 2:
        return TEXT_ACT3_DESC;
    default:
        return TEXT_NONE;
    }
}

TextId text_relic_name(RelicId id)
{
    switch (id) {
    case RELIC_VERMILION_INKSTONE:
        return TEXT_RELIC_VERMILION_INKSTONE_NAME;
    case RELIC_THUNDER_DRUM:
        return TEXT_RELIC_THUNDER_DRUM_NAME;
    case RELIC_TENGU_FAN:
        return TEXT_RELIC_TENGU_FAN_NAME;
    case RELIC_INK_DYED_SHRINE:
        return TEXT_RELIC_INK_DYED_SHRINE_NAME;
    case RELIC_TWIN_BRUSH:
        return TEXT_RELIC_TWIN_BRUSH_NAME;
    case RELIC_ROSARY_SWIRL:
        return TEXT_RELIC_ROSARY_SWIRL_NAME;
    case RELIC_PACT_OF_FIRE:
        return TEXT_RELIC_PACT_OF_FIRE_NAME;
    case RELIC_LINGERING_INK:
        return TEXT_RELIC_LINGERING_INK_NAME;
    case RELIC_WIND_RETURN:
        return TEXT_RELIC_WIND_RETURN_NAME;
    case RELIC_SEAL_OF_TRINITY:
        return TEXT_RELIC_SEAL_OF_TRINITY_NAME;
    case RELIC_INKSTORM_SECRET:
        return TEXT_RELIC_INKSTORM_SECRET_NAME;
    case RELIC_THUNDERFIRE_GEM:
        return TEXT_RELIC_THUNDERFIRE_GEM_NAME;
    case RELIC_ONI_TILE:
        return TEXT_RELIC_ONI_TILE_NAME;
    case RELIC_ENDLESS_BRUSH:
        return TEXT_RELIC_ENDLESS_BRUSH_NAME;
    case RELIC_NIGHT_PARADE_SCROLL:
        return TEXT_RELIC_NIGHT_PARADE_SCROLL_NAME;
    default:
        return TEXT_NONE;
    }
}

TextId text_relic_effect(RelicId id)
{
    switch (id) {
    case RELIC_VERMILION_INKSTONE:
        return TEXT_RELIC_VERMILION_INKSTONE_EFFECT;
    case RELIC_THUNDER_DRUM:
        return TEXT_RELIC_THUNDER_DRUM_EFFECT;
    case RELIC_TENGU_FAN:
        return TEXT_RELIC_TENGU_FAN_EFFECT;
    case RELIC_INK_DYED_SHRINE:
        return TEXT_RELIC_INK_DYED_SHRINE_EFFECT;
    case RELIC_TWIN_BRUSH:
        return TEXT_RELIC_TWIN_BRUSH_EFFECT;
    case RELIC_ROSARY_SWIRL:
        return TEXT_RELIC_ROSARY_SWIRL_EFFECT;
    case RELIC_PACT_OF_FIRE:
        return TEXT_RELIC_PACT_OF_FIRE_EFFECT;
    case RELIC_LINGERING_INK:
        return TEXT_RELIC_LINGERING_INK_EFFECT;
    case RELIC_WIND_RETURN:
        return TEXT_RELIC_WIND_RETURN_EFFECT;
    case RELIC_SEAL_OF_TRINITY:
        return TEXT_RELIC_SEAL_OF_TRINITY_EFFECT;
    case RELIC_INKSTORM_SECRET:
        return TEXT_RELIC_INKSTORM_SECRET_EFFECT;
    case RELIC_THUNDERFIRE_GEM:
        return TEXT_RELIC_THUNDERFIRE_GEM_EFFECT;
    case RELIC_ONI_TILE:
        return TEXT_RELIC_ONI_TILE_EFFECT;
    case RELIC_ENDLESS_BRUSH:
        return TEXT_RELIC_ENDLESS_BRUSH_EFFECT;
    case RELIC_NIGHT_PARADE_SCROLL:
        return TEXT_RELIC_NIGHT_PARADE_SCROLL_EFFECT;
    default:
        return TEXT_NONE;
    }
}

TextId text_relic_tradeoff(RelicId id)
{
    switch (id) {
    case RELIC_VERMILION_INKSTONE:
        return TEXT_RELIC_VERMILION_INKSTONE_TRADEOFF;
    case RELIC_TENGU_FAN:
        return TEXT_RELIC_TENGU_FAN_TRADEOFF;
    case RELIC_TWIN_BRUSH:
        return TEXT_RELIC_TWIN_BRUSH_TRADEOFF;
    case RELIC_PACT_OF_FIRE:
        return TEXT_RELIC_PACT_OF_FIRE_TRADEOFF;
    case RELIC_INKSTORM_SECRET:
        return TEXT_RELIC_INKSTORM_SECRET_TRADEOFF;
    case RELIC_ENDLESS_BRUSH:
        return TEXT_RELIC_ENDLESS_BRUSH_TRADEOFF;
    case RELIC_NIGHT_PARADE_SCROLL:
        return TEXT_RELIC_NIGHT_PARADE_SCROLL_TRADEOFF;
    default:
        return TEXT_NONE;
    }
}

TextId text_shop_upgrade_name(MetaUpgradeKind kind)
{
    switch (kind) {
    case META_UPG_SHRINE_HP:
        return TEXT_SHOP_UPG_SHRINE_HP_NAME;
    case META_UPG_INK_MAX:
        return TEXT_SHOP_UPG_INK_MAX_NAME;
    case META_UPG_REROLLS:
        return TEXT_SHOP_UPG_REROLLS_NAME;
    case META_UPG_INK_REGEN:
        return TEXT_SHOP_UPG_INK_REGEN_NAME;
    case META_UPG_START_CARD:
        return TEXT_SHOP_UPG_START_CARD_NAME;
    default:
        return TEXT_NONE;
    }
}

TextId text_shop_upgrade_desc(MetaUpgradeKind kind)
{
    switch (kind) {
    case META_UPG_SHRINE_HP:
        return TEXT_SHOP_UPG_SHRINE_HP_DESC;
    case META_UPG_INK_MAX:
        return TEXT_SHOP_UPG_INK_MAX_DESC;
    case META_UPG_REROLLS:
        return TEXT_SHOP_UPG_REROLLS_DESC;
    case META_UPG_INK_REGEN:
        return TEXT_SHOP_UPG_INK_REGEN_DESC;
    case META_UPG_START_CARD:
        return TEXT_SHOP_UPG_START_CARD_DESC;
    default:
        return TEXT_NONE;
    }
}

TextId text_shop_relic_name(uint32_t slot)
{
    if (slot >= (uint32_t)META_RELIC_UNLOCK_COUNT) {
        return TEXT_NONE;
    }
    return (TextId)(TEXT_SHOP_RELIC_0_NAME + (int)slot * 2);
}

TextId text_shop_relic_desc(uint32_t slot)
{
    if (slot >= (uint32_t)META_RELIC_UNLOCK_COUNT) {
        return TEXT_NONE;
    }
    return (TextId)(TEXT_SHOP_RELIC_0_DESC + (int)slot * 2);
}

TextId text_brush_name(BrushStyleId style)
{
    switch (style) {
    case BRUSH_STYLE_HEAVY:
        return TEXT_BRUSH_HEAVY_NAME;
    case BRUSH_STYLE_EMBER:
        return TEXT_BRUSH_EMBER_NAME;
    case BRUSH_STYLE_QUILL:
        return TEXT_BRUSH_QUILL_NAME;
    default:
        return TEXT_NONE;
    }
}

TextId text_brush_desc(BrushStyleId style)
{
    switch (style) {
    case BRUSH_STYLE_HEAVY:
        return TEXT_BRUSH_HEAVY_DESC;
    case BRUSH_STYLE_EMBER:
        return TEXT_BRUSH_EMBER_DESC;
    case BRUSH_STYLE_QUILL:
        return TEXT_BRUSH_QUILL_DESC;
    default:
        return TEXT_NONE;
    }
}

TextId text_brush_stats(BrushStyleId style)
{
    switch (style) {
    case BRUSH_STYLE_HEAVY:
        return TEXT_BRUSH_HEAVY_STATS;
    case BRUSH_STYLE_EMBER:
        return TEXT_BRUSH_EMBER_STATS;
    case BRUSH_STYLE_QUILL:
        return TEXT_BRUSH_QUILL_STATS;
    default:
        return TEXT_NONE;
    }
}

TextId text_brush_recommended(BrushStyleId style)
{
    switch (style) {
    case BRUSH_STYLE_HEAVY:
        return TEXT_BRUSH_HEAVY_REC;
    case BRUSH_STYLE_EMBER:
        return TEXT_BRUSH_EMBER_REC;
    case BRUSH_STYLE_QUILL:
        return TEXT_BRUSH_QUILL_REC;
    default:
        return TEXT_NONE;
    }
}

TextId text_hint_message(HintId id)
{
    if ((unsigned)id >= (unsigned)HINT_COUNT) {
        return TEXT_NONE;
    }
    return (TextId)(TEXT_HINT_STROKE + (int)id);
}

static TextId paired_text(TextId first, int32_t idx, int32_t count, int32_t offset)
{
    if (idx < 0 || idx >= count) {
        return TEXT_NONE;
    }
    return (TextId)((int32_t)first + idx * 2 + offset);
}

TextId text_ougi_name(OugiId id)
{
    return paired_text(TEXT_OUGI_PHOENIX_DANCE_NAME, (int32_t)id, OUGI_COUNT, 0);
}

TextId text_ougi_effect(OugiId id)
{
    return paired_text(TEXT_OUGI_PHOENIX_DANCE_NAME, (int32_t)id, OUGI_COUNT, 1);
}

TextId text_omen_name(OmenId id)
{
    return paired_text(TEXT_OMEN_CALM_NAME, (int32_t)id, OMEN_COUNT, 0);
}

TextId text_omen_cost(OmenId id)
{
    return paired_text(TEXT_OMEN_CALM_NAME, (int32_t)id, OMEN_COUNT, 1);
}

TextId text_boon_desc(BoonId id)
{
    if ((unsigned)id >= (unsigned)BOON_COUNT) {
        return TEXT_NONE;
    }
    return (TextId)((int)TEXT_BOON_NONE + (int)id);
}

TextId text_formation_name(FormationId id)
{
    if (id <= FORMATION_NONE || id >= FORMATION_COUNT) {
        return TEXT_NONE;
    }
    return (TextId)((int)TEXT_FORMATION_ARROW_WALL + (int)id - 1);
}

TextId text_rank_name(int32_t rank)
{
    return paired_text(TEXT_RANK_0_NAME, rank, META_MAX_RANK + 1, 0);
}

TextId text_rank_desc(int32_t rank)
{
    return paired_text(TEXT_RANK_0_NAME, rank, META_MAX_RANK + 1, 1);
}

TextId text_goal_name(MetaGoalId id)
{
    return paired_text(TEXT_GOAL_FIRST_RUN_NAME, (int32_t)id, META_GOAL_COUNT, 0);
}

TextId text_goal_desc(MetaGoalId id)
{
    return paired_text(TEXT_GOAL_FIRST_RUN_NAME, (int32_t)id, META_GOAL_COUNT, 1);
}

TextId text_goal_category(MetaGoalCategory cat)
{
    if ((unsigned)cat >= (unsigned)META_GOAL_CAT_COUNT) {
        return TEXT_NONE;
    }
    return (TextId)((int)TEXT_GOAL_CAT_FIRST_STEPS + (int)cat);
}

void text_fill(char *out, size_t cap, TextId id, bool use_ja, const char *const *args,
               int32_t arg_count)
{
    if (out == NULL || cap == 0) {
        return;
    }
    size_t n = 0;
    const char *src = text_get(id, use_ja);
    while (*src != '\0') {
        const char *piece = src;
        size_t len = text_utf8_next(src, 0, strlen(src));
        size_t step = len;
        if (src[0] == '{' && src[1] >= '0' && src[1] <= '9' && src[2] == '}') {
            const int32_t slot = src[1] - '0';
            piece = args != NULL && slot < arg_count && args[slot] != NULL ? args[slot] : "";
            len = strlen(piece);
            step = 3;
        }
        const size_t room = cap - 1 - n;
        const size_t take = text_utf8_clip(piece, len, room);
        memcpy(out + n, piece, take);
        n += take;
        if (take < len) {
            break;
        }
        src += step;
    }
    out[n] = '\0';
}
