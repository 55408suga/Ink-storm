#ifndef INK_RENDER_H
#define INK_RENDER_H

#include "game.h"
#include "raylib.h"
#include "render_rules.h"
#include "sprite_rules.h"
#include "text_layout.h"
#include "text_table.h"
#include "ui_view.h"
#include "vfx_rules.h"
#include "yokai_parts.h"

#include <stdbool.h>
#include <stdint.h>

#define RENDER_MAX_SPARKS 512
#define RENDER_MAX_BOLTS 32
#define RENDER_MAX_SEALS 16
#define RENDER_MAX_CALLOUTS 24
#define RENDER_MAX_STROKES 64
#define RENDER_MAX_CRACKS 8
#define RENDER_MAX_INTRO_QUEUE 8
#define RENDER_MAX_SCENES 12
#define RENDER_MAX_GHOSTS 24
#define RENDER_MAX_PULLS 24
#define RENDER_MAX_PINS 24
#define RENDER_TRAIL_STEPS 3
#define RENDER_RYU_TRAIL_LEN 24
#define SETTINGS_ROW_COUNT 10
#define RENDER_INK_LUT_LEVELS 256
#define RENDER_GRAD_LUT_LEVELS 24
#define RENDER_ELEM_LUT_LEVELS 64
#define RENDER_GUIDE_CACHE_SLOTS 48
#define RENDER_CACHED_LINE_CAP 192

typedef struct {
    char src[512];
    char lines[TEXT_LAYOUT_MAX_LINES][RENDER_CACHED_LINE_CAP];
    float x[TEXT_LAYOUT_MAX_LINES];
    float y[TEXT_LAYOUT_MAX_LINES];
    int32_t line_count;
    float font_size;
    Rectangle box;
    float req_size;
    float min_size;
    bool title_font;
    bool center;
    bool is_wrapped;
} RenderCachedText;

typedef struct {
    bool valid;
    int32_t page;
    bool use_ja;
    unsigned int body_font_id;
    unsigned int title_font_id;
    Rectangle panel_rect;
    int32_t count;
    int32_t cursor;
    RenderCachedText slots[RENDER_GUIDE_CACHE_SLOTS];
} GuideTextCache;

typedef struct {
    bool use_post;
    uint32_t fault_mask;
    const char *font_path;
    const char *title_font_path;
    const char *sprite_dir; /* NULL なら手続き描画のみ。render_init の間だけ借用する */
} RenderOptions;

typedef struct {
    /* アトラスを転送済みで、1 群以上が揃っている */
    bool enabled;
    /* render_close で解放する */
    Texture2D atlas;
    /* 一筆龍の帯胴体・縁の専用反復テクスチャ（render_close で解放する） */
    Texture2D ryu_band_tex;
    Texture2D ryu_band_halo_tex;
    /* 水墨外周背景テクスチャ（render_close で解放する） */
    Texture2D bg_tex[SPR_BG_COUNT];
    bool present[SPR_COUNT];
    bool group_ok[SPR_GROUP_COUNT];
    int32_t loaded;
    int32_t groups_ok;
    int32_t bgs_loaded;
    /* 起動時の読み込み・縁取り・転送にかかった時間 */
    double load_ms;
} SpriteBank;

/* 1 フレームの描画計画。毎フレーム作り直し、縁取り・体・乗算・芯の各段で共有する */
typedef struct {
    bool valid;
    uint32_t gen;
    uint32_t seed; /* 6 tick ごとのボイルの種 */
    SpritePlan plan;
} SpriteFrameEntry;

typedef struct {
    uint64_t frame; /* 作ったときの frames_drawn。古い計画を使わない */
    bool built;
    uint32_t high_water;
    SpriteFrameEntry ent[ECS_MAX_ENTITIES];
    bool shrine_ok[GAME_MAX_SHRINES];
    SpritePlan shrine[GAME_MAX_SHRINES];
    uint16_t lanterns[ECS_MAX_ENTITIES];
    int32_t lantern_n;
    bool ryu_ok;
    EntityId ryu_id;
    GameVec2 ryu_spine[RENDER_RYU_SPINE_PTS];
    int32_t ryu_spine_n;
} SpriteFrameCache;

/* 一筆龍の撃破時は頭が即座に ECS から消えるため、最後に描いた姿を描画側で持ってほどく */
typedef struct {
    bool live;   /* 生きている頭の最後の姿を保持している */
    bool active; /* ほどきの最中 */
    uint64_t snap_tick;
    EntityId head_id;
    SpritePlan plan;
    GameVec2 spine[RENDER_RYU_SPINE_PTS];
    int32_t spine_n;
    bool awakened;
    uint8_t broken_mask;
    uint32_t seed;
    float x, y, radius;
    float t_s;
} RyuDeathSnap;

/* 新しい妖の動きのうち、1 フレームの状態だけでは決まらない分。世代が変わったら初期化する */
typedef struct {
    uint32_t gen;
    uint64_t tick; /* 最後に進めたティック */
    int8_t face;
    uint32_t turn_tick;
    float heading; /* 遅れて追う進行方向。人魂の尾のしなりに使う */
    int32_t layers;
    uint32_t pop_tick; /* 達磨の段が抜けた時刻 */
    int32_t state;
    uint32_t state_tick;
} YokaiMemo;

typedef struct {
    Texture2D atlas; /* render_close で解放する。0 なら筆描画プリミティブで代わりに描く */
    YokaiPartCell cells[YP_COUNT];
    YokaiMemo memo[ECS_MAX_ENTITIES];
    double wait_ms; /* 起動時に描き終わるのを待った時間 */
} YokaiBank;

/* 宵闇の幕。前フレームが描画中のテクスチャへ転送しないよう 2 枚を交互に使う */
typedef struct {
    Texture2D veil_tex[2];
    int32_t veil_slot;
    float veil_fade;
    uint64_t veil_tick;
    Color veil_ramp[256]; /* 灯の近さ → 幕の色 */
    Color veil_px[FLUID_N];
} PropsBank;

typedef struct {
    Rectangle cards[GAME_MAX_REWARD_CHOICES];
    int32_t card_count;
    Rectangle repair_rect;
    bool has_repair;
    Rectangle reroll_rect;
    bool has_reroll;
    Rectangle crystal_rect;
    bool has_crystal;
} RewardLayout;

#define GUIDE_HOVER_PREV GUIDE_SLIDE_COUNT
#define GUIDE_HOVER_NEXT (GUIDE_SLIDE_COUNT + 1)
#define GUIDE_HOVER_CLOSE (GUIDE_SLIDE_COUNT + 2)

typedef struct {
    Rectangle items[LOBBY_MENU_COUNT]; /* indexed by LobbyItem */
    Rectangle title_rect;
    Rectangle footer_rect;
    Rectangle brush_rect;
    Rectangle hint_rect;
} LobbyLayout;

typedef struct {
    Rectangle panel_rect;
    Rectangle prev_rect;
    Rectangle next_rect;
    Rectangle close_rect;
    Rectangle dots[GUIDE_SLIDE_COUNT];
} GuideLayout;

#define BRUSH_HOVER_BACK BRUSH_STYLE_COUNT
#define BRUSH_HOVER_RANK_DOWN (BRUSH_STYLE_COUNT + 1)
#define BRUSH_HOVER_RANK_UP (BRUSH_STYLE_COUNT + 2)

typedef struct {
    Rectangle cards[BRUSH_STYLE_COUNT];
    Rectangle rank_rect;
    Rectangle rank_down_rect;
    Rectangle rank_up_rect;
    Rectangle back_rect;
} BrushSelectLayout;

typedef struct {
    Rectangle columns[META_GOAL_CAT_COUNT];
    Rectangle cells[META_GOAL_COUNT];
    Rectangle detail_rect;
    Rectangle back_rect;
} GoalsLayout;

typedef struct {
    Rectangle panel_rect;
    Rectangle start_rect;
    Rectangle back_rect;
} DailyLayout;

typedef struct {
    Rectangle upgrades[META_UPG_COUNT];
    Rectangle relics[META_RELIC_UNLOCK_COUNT];
    Rectangle back_rect;
} BokuanLayout;

typedef struct {
    Rectangle items[4]; /* 0: Resume, 1: Restart, 2: Settings, 3: Lobby */
    Rectangle confirm_yes;
    Rectangle confirm_no;
} PauseLayout;

typedef struct {
    Rectangle rows[SETTINGS_ROW_COUNT];
    Rectangle minus_rects[SETTINGS_ROW_COUNT];
    Rectangle plus_rects[SETTINGS_ROW_COUNT];
    Rectangle reset_hints_rect;
    Rectangle reset_defaults_rect;
    Rectangle back_rect;
} SettingsLayout;

typedef struct {
    Rectangle endless_rect;
    bool has_endless;
    Rectangle lobby_rect;
    Rectangle retry_rect;
} ResultLayout;

typedef enum {
    VFX_SPARK_DROP = 0, /* teardrop flung along its velocity */
    VFX_SPARK_FLECK,    /* 金砂子: a tumbling leaf of gold */
    VFX_SPARK_EMBER,    /* rises and flickers out */
} VfxSparkLook;

typedef struct {
    bool active;
    float x, y;
    float vx, vy;
    float size;
    float age, life;
    int32_t color_id;
    uint32_t seed;
    bool is_wash;
    int32_t look; /* VfxSparkLook */
    float grav;
} VfxSpark;

typedef struct {
    bool active;
    float x1, y1, x2, y2;
    float age, life;
    uint32_t seed;
} VfxBolt;

typedef enum {
    SEAL_PRIO_STAMP = 1, /* UI confirmations (reward pick) */
    SEAL_PRIO_REACTION,  /* elemental reactions (Cataclysm) */
    SEAL_PRIO_MILESTONE  /* wave / act clear */
} SealPriority;

typedef struct {
    bool active;
    TextId glyph;
    float x, y;
    float size;
    int32_t style;
    int32_t priority;
    float age, life;
} VfxSeal;

typedef struct {
    bool active;
    TextId text_id;
    int32_t count_arg;
    float x, y;
    float age, life;
    int32_t color_id;
    bool large;
    bool is_break_callout;
    bool break_is_intruder;
    float size; /* overrides the size implied by large when > 0 */
    bool placed;
    float box_w, box_h;
} VfxCallout;

typedef enum {
    VFX_STROKE_CYCLONE = 0,
    VFX_STROKE_GALE,
    VFX_STROKE_ACT_WIPE,
    VFX_STROKE_ORB_TRAIL,
    VFX_STROKE_BOSS_BURST,
    VFX_STROKE_THUNDERBURST,
    VFX_STROKE_CATACLYSM,
    VFX_STROKE_BOUNCE,
    VFX_STROKE_NUE_TRAIL,
    VFX_STROKE_ORB_BREAK,
    VFX_STROKE_PURIFY_RING,
    VFX_STROKE_RIPPLE,
    VFX_STROKE_WARD,
    VFX_STROKE_COUNTER,
    VFX_STROKE_BREAK_RING,
    VFX_STROKE_SPLASH,     /* fan of flung brush flicks along dx,dy */
    VFX_STROKE_SLAM,       /* flattened impact against a wall or a body */
    VFX_STROKE_DEFLECT,    /* short tick across the turned shot */
    VFX_STROKE_STAIN,      /* soaked patch that stays under the figures */
    VFX_STROKE_SHRINE_HIT, /* where the blow on the shrine came from */
    VFX_STROKE_MUZZLE,     /* recoil flick behind a fired shot */
    VFX_STROKE_LANDING,    /* dust pressed out sideways by a landing */
    VFX_STROKE_COUNT
} VfxStrokeKind;

typedef struct {
    bool active;
    int32_t kind;  /* VfxStrokeKind */
    int32_t style; /* BrushStyleId for cyclone/gale/ripple, -1 for neutral */
    float x, y, dx, dy;
    float radius;
    float spin;
    float age, life;
    uint32_t seed;
    int32_t pal;   /* PaletteId of splash, stain and muzzle flicks */
    int32_t count; /* flicks in a splash */
    float width;
} VfxStroke;

typedef struct {
    bool active;
    float x, y, dx, dy;
    float age, life;
    uint32_t seed;
} VfxCrack;

/* Staged effects of the overhaul events: one slot holds a whole choreographed moment. */
typedef enum {
    VFX_SCENE_ENSO = 0,
    VFX_SCENE_JUST,
    VFX_SCENE_BLAST,
    VFX_SCENE_GUARD,
    VFX_SCENE_LAYER,
    VFX_SCENE_TREASURE,
    VFX_SCENE_TORII,
    VFX_SCENE_SHISHIODOSHI,
    VFX_SCENE_TRINITY,
    VFX_SCENE_OUGI,
    VFX_SCENE_BOSS_DEATH,
    VFX_SCENE_BOSS_PHASE,
    VFX_SCENE_WALL,
    VFX_SCENE_COUNT
} VfxSceneKind;

typedef struct {
    bool active;
    int32_t kind;  /* VfxSceneKind */
    int32_t value; /* tier, TreasureEvent, GimmickElemKind, OugiId or EnemyDefId */
    float x, y, dx, dy;
    float radius;
    float age, life;
    uint32_t seed;
    int32_t stage; /* one-shot cues already fired */
    GameVec2 path[VFX_ENSO_LOOP_PTS];
    int32_t path_n;
} VfxScene;

/* 〆 seal struck over a foe caught by an ensō; follows it while it lives. */
typedef struct {
    bool active;
    EntityId id;
    float x, y;
    float size;
    float age, life;
    uint32_t seed;
} VfxPin;

/* An ink orb on its way into the brush. It homes on the live cursor, so it always arrives. */
typedef struct {
    bool active;
    float x, y, vx, vy;
    float age, life;
    uint32_t seed;
} VfxPull;

/* A slain figure: the simulation drops the entity on the killing tick. */
typedef struct {
    bool active;
    bool painted;
    bool pinned;
    bool boss;
    EnemyDefId def_id;
    SpritePlan plan;
    TransformComp tr;
    VelocityComp vel;
    EnemyComp en;
    float dx, dy;
    float age, life;
    uint32_t seed;
} VfxGhost;

/* What the renderer remembers of one foe between ticks, to animate changes of state. */
typedef struct {
    uint32_t gen;
    bool live;
    EnemyDefId def_id;
    SpriteWeight weight;
    TransformComp tr;
    VelocityComp vel;
    EnemyComp en;
    int32_t hp;
    float age;
    float hit_t, hit_dx, hit_dy, hit_amp;
    float recoil_t, aim_dx, aim_dy;
    float charge; /* last windup or boss telegraph */
    float land_t;
    float hop;
    float trail_t;
    GameVec2 trail[RENDER_TRAIL_STEPS];
    int32_t trail_n;
} CharAnim;

typedef struct {
    double draw_ms;
    uint32_t prim_verts;
    uint32_t blend_switches;
} RenderMetrics;

struct rlRenderBatch;

typedef struct {
    struct rlRenderBatch *batch; /* render_init で確保し render_close で解放する */
    Shader post_shader;
    int post_grain_loc;
    Shader grain_shader;
    RenderTexture2D grain; /* 紙目と周辺減光の焼き込み。出力先と同じ大きさ */
    bool post_enabled;
    bool post_applied; /* the frame being drawn really went through the post shader */
    RenderTexture2D scene;
    /* 不透明な和紙＋山水背景（画面揺れ用に四辺 16px の余白付き） */
    RenderTexture2D bg_cache;
    int32_t bg_cached_kind; /* BgKind。未生成は -1 */
    int32_t bg_cached_act;
    Texture2D paper_tex; /* 継ぎ目のない 512x512 和紙（REPEAT） */
    Shader fluid_shader;
    int fluid_paper_loc;
    int fluid_max_dye_loc;
    /* 流体テクスチャは 2 枚ずつ交互に更新し、前フレームが描画中のテクスチャへ転送して
     * CPU が GPU の完了を待つ暗黙の同期を避ける */
    Texture2D fluid_field_tex[2]; /* GPU 経路: (ink, fire, storm, solid) RGBA8 */
    Texture2D fluid_ink_tex[2];   /* CPU 経路: 墨の乗算色 */
    Texture2D fluid_elem_tex[2];  /* CPU 経路: 火・雷の乗算済みアルファ */
    int32_t fluid_tex_slot;
    FluidUploadCache fluid_cache;
    unsigned char fluid_field_px[FLUID_N * 4];
    Color fluid_ink_px[FLUID_N];
    Color fluid_elem_px[FLUID_N];
    /* CPU 経路の色テーブル（濃度は sqrt 量子化）: 墨 [濃度][勾配]、火・雷 [火][雷] */
    Color fluid_ink_lut[RENDER_INK_LUT_LEVELS * RENDER_GRAD_LUT_LEVELS];
    Color fluid_elem_lut[RENDER_ELEM_LUT_LEVELS * RENDER_ELEM_LUT_LEVELS];

    Font font_body;
    Font font_title;
    bool custom_fonts;
    bool owns_body_font;
    bool owns_title_font;
    bool title_is_brush;
    bool use_ja;

    uint64_t frames_drawn;
    uint64_t vfx_rng;
    uint64_t events_seen;
    float vfx_time;
    /* Above 60 Hz: share of the last tick still to be shown, set by the app before each draw. 0
     * draws effects exactly where the tick left them. */
    float sub_tick;
    float fx_step; /* seconds effects advanced on the last tick; shorter during a hitstop */
    float rain_phase_x;
    float rain_phase_y;
    GuideTextCache guide_cache;

    /* Screen shake & flash rate limiter */
    VfxShakePool shake_pool;
    float shake_t;
    float shake_amp;
    float shake_mag;
    float flash_t;
    float flash_times[4];
    int32_t flash_count;
    VfxThunderburstThrottle thunderburst_fx;
    float feather_callout_cd;
    float lightning_rod_callout_cd;
    float blazing_callout_cd;
    float cataclysm_callout_cd;
    VfxPunch punch;
    float fx_hold_t; /* 見切り freezes sparks and strokes for a moment */
    float just_callout_cd;
    float guard_callout_cd;
    float blast_callout_cd;
    float blast_chain_t; /* time left in which another blast counts as part of the same chain */
    float layer_callout_cd;
    float torii_callout_cd;
    float ougi_callout_cd[OUGI_COUNT];
    int32_t recent_kills;
    float recent_kill_t;
    int32_t threat_count;
    uint64_t vfx_under_frame; /* frames_drawn + 1 of the last ground-layer pass */

    /* Banners, intro queue, major effects */
    float boss_banner_t;
    EnemyDefId boss_banner_id;
    bool boss_banner_intruder;
    bool tall_banner_left;
    bool act_clear_pending;
    bool calm;        /* reduce_flash of the frame being drawn */
    bool anim_primed; /* figures present on the first tick after a reset skip their entrance */
    float clear_banner_t;
    TextId clear_banner_text;
    float gameover_drip_t;
    bool gameover_drip_active;
    float victory_scroll_t;
    float reward_anim_t;
    float reward_reroll_t;
    uint32_t last_reward_serial;
    uint32_t reveal_serial; /* offer whose 奥義 / 金札 reveal started at reveal_t0 (vfx_time) */
    float reveal_t0;
    int32_t chain_seen; /* chain length the peak below was measured at */
    float chain_grace_peak;
    float skill_deny_t[SKILL_COUNT];
    float shrine_flicker_t;
    float shrine_kick_t, shrine_kick_dx, shrine_kick_dy;
    int32_t major_fx_active;

    /* Side banner for formations and omens, and the reward ceremony over the next wave's start */
    TextId tall_banner_text;
    float tall_banner_t;
    int32_t tall_banner_omen; /* OmenId, or -1 for a formation */
    /* A boss's burst opens the act-clear banner, so the banner waits for it */
    float act_clear_wait_t, act_clear_x, act_clear_y;
    float reward_fx_t;
    int32_t reward_fx_ougi; /* OugiId, or -1 for a gold card */
    float brush_gulp_t;

    /* Last stroke path seen while it was still open: closing it clears the live one */
    GameVec2 enso_path[GAME_ENSO_PATH_CAP];
    int32_t enso_path_n;

    /* Act 3 wind telegraph & boss visual history */
    float wind_telegraph_t;
    int32_t wind_telegraph_dir;
    Vector2 ryu_trail[RENDER_RYU_TRAIL_LEN];
    int32_t ryu_trail_n;
    EntityId ryu_trail_id;
    float ryu_awaken_t;
    float ryu_ward_flash_t;

    /* Bounce orb & Nue dash tracking */
    int32_t prev_proj_bounces[ECS_MAX_ENTITIES];
    uint32_t prev_proj_gen[ECS_MAX_ENTITIES];
    Vector2 prev_nue_pos;
    EntityId prev_nue_id;

    /* 描いた絵の向き（±0.25 の履歴付き）と紙の裏返し。世代が変わったら初期化する */
    SpriteBank sprites;
    int8_t sprite_face[ECS_MAX_ENTITIES];
    uint32_t sprite_turn_tick[ECS_MAX_ENTITIES];
    uint32_t sprite_face_gen[ECS_MAX_ENTITIES];
    SpriteFrameCache sprite_frame;
    RyuDeathSnap ryu_snap;
    YokaiBank yokai;
    PropsBank props;

    EnemyDefId intro_queue[RENDER_MAX_INTRO_QUEUE];
    int32_t intro_head;
    int32_t intro_count;
    float intro_t;

    VfxSpark sparks[RENDER_MAX_SPARKS];
    int32_t spark_cursor;
    VfxBolt bolts[RENDER_MAX_BOLTS];
    int32_t bolt_cursor;
    VfxSeal seals[RENDER_MAX_SEALS];
    int32_t seal_cursor;
    VfxCallout callouts[RENDER_MAX_CALLOUTS];
    int32_t callout_cursor;
    VfxStroke strokes[RENDER_MAX_STROKES];
    int32_t stroke_cursor;
    VfxCrack cracks[RENDER_MAX_CRACKS];
    int32_t crack_cursor;
    VfxScene scenes[RENDER_MAX_SCENES];
    int32_t scene_cursor;
    VfxPin pins[RENDER_MAX_PINS];
    int32_t pin_cursor;
    VfxPull pulls[RENDER_MAX_PULLS];
    int32_t pull_cursor;
    VfxGhost ghosts[RENDER_MAX_GHOSTS];
    int32_t ghost_cursor;
    CharAnim anim[ECS_MAX_ENTITIES];
    float boss_phase_t[2]; /* act boss, intruder: both may change phase within one display */

    int32_t cur_blend;
    RenderViewport viewport;
    int target_w;
    int target_h;
    RenderMetrics metrics;
    RenderMetrics last_metrics;
} RenderState;

void render_init(RenderState *r, const RenderOptions *opt);
void render_reset_vfx(RenderState *r, uint64_t seed);
void render_invalidate_fluid_cache(RenderState *r);
bool render_post_available(const RenderState *r);
void render_set_post_enabled(RenderState *r, bool enabled);
void render_set_lang_mode(RenderState *r, UiLangMode mode);
void render_consume_events(RenderState *r, const GameState *g);
void render_update_vfx(RenderState *r, const GameState *g, float dt);
void render_draw(RenderState *r, const GameState *g, const UiView *ui);
void render_draw_to_texture(RenderState *r, const GameState *g, const UiView *ui,
                            RenderTexture2D target);
bool render_texture_usable(RenderTexture2D target); /* ID・添付に加えて FBO の完全性も検査 */
Vector2 render_screen_to_logical(Vector2 screen_pos);
void render_close(RenderState *r);

void render_reward_layout(const GameState *g, RewardLayout *out);
void render_lobby_layout(LobbyLayout *out);
void render_guide_layout(GuideLayout *out);
void render_brush_select_layout(BrushSelectLayout *out);
void render_bokuan_layout(BokuanLayout *out);
void render_goals_layout(GoalsLayout *out);
void render_daily_layout(DailyLayout *out);
void render_pause_layout(PauseLayout *out);
void render_settings_layout(SettingsLayout *out);
void render_result_layout(bool show_endless, ResultLayout *out);
bool render_result_offers_endless(const GameState *g);

#endif
