#include "yokai_atlas.h"

#include "load_jobs.h"
#include "sumi_canvas.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

struct YokaiLoad {
    LoadJobs *jobs;
    unsigned char *atlas;
    float *grain;
    YokaiPartCell cells[YP_COUNT];
    int32_t order[YP_COUNT];
    bool ok[YP_COUNT];
};

static void run_part_job(void *ctx, int32_t index)
{
    YokaiLoad *load = ctx;
    const int32_t id = load->order[index];
    load->ok[id] = yokai_part_paint((YokaiPartId)id, &load->cells[id], load->grain, load->atlas);
}

static int32_t cell_area(const YokaiPartCell *c) { return (int32_t)(c->tw * c->th); }

/* 最後に大きな 1 枚だけが残って全員がそれを待つ形を避けるため、広い区画から配る */
static void order_by_area(YokaiLoad *load)
{
    for (int32_t i = 0; i < YP_COUNT; ++i) {
        int32_t k = i;
        while (k > 0 && cell_area(&load->cells[load->order[k - 1]]) < cell_area(&load->cells[i])) {
            load->order[k] = load->order[k - 1];
            --k;
        }
        load->order[k] = i;
    }
}

static void free_load(YokaiLoad *load)
{
    if (load != NULL) {
        free(load->atlas);
        free(load->grain);
        free(load);
    }
}

YokaiLoad *render_yokai_load_begin(const RenderOptions *opt)
{
    if (opt != NULL && (opt->fault_mask & RENDER_FAULT_SPRITES) != 0u) {
        return NULL;
    }
    YokaiLoad *load = calloc(1, sizeof *load);
    if (load == NULL) {
        return NULL;
    }
    load->atlas = calloc(1, (size_t)YOKAI_ATLAS_W * YOKAI_ATLAS_H * 4u);
    load->grain = malloc((size_t)SUMI_GRAIN_PX * SUMI_GRAIN_PX * sizeof *load->grain);
    if (load->atlas == NULL || load->grain == NULL || !yokai_parts_layout(load->cells)) {
        free_load(load);
        return NULL;
    }
    sumi_canvas_grain_init(load->grain);
    order_by_area(load);
    load->jobs = load_jobs_start(run_part_job, load, YP_COUNT);
    return load;
}

void render_yokai_init(RenderState *r, YokaiLoad *load)
{
    if (r == NULL) {
        return;
    }
    YokaiBank *bank = &r->yokai;
    memset(bank, 0, sizeof *bank);
    /* 絵がなくても、外形の関節と寸法には区画の範囲を使う */
    (void)yokai_parts_layout(bank->cells);
    if (load == NULL) {
        TraceLog(LOG_WARNING, "INKSTORM: yokai parts not painted; drawing plain strokes");
        return;
    }
    const double t0 = GetTime();
    if (load->jobs != NULL) {
        load_jobs_finish(load->jobs);
    } else {
        for (int32_t i = 0; i < YP_COUNT; ++i) {
            run_part_job(load, i);
        }
    }
    bool ok = true;
    for (int32_t i = 0; i < YP_COUNT; ++i) {
        ok = ok && load->ok[i];
    }
    if (ok) {
        const Image img = {.data = load->atlas,
                           .width = YOKAI_ATLAS_W,
                           .height = YOKAI_ATLAS_H,
                           .mipmaps = 1,
                           .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        bank->atlas = LoadTextureFromImage(img);
    }
    free_load(load);
    if (bank->atlas.id == 0) {
        TraceLog(LOG_WARNING, "INKSTORM: yokai atlas unavailable; drawing plain strokes");
        return;
    }
    GenTextureMipmaps(&bank->atlas);
    SetTextureFilter(bank->atlas, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(bank->atlas, TEXTURE_WRAP_CLAMP);
    bank->wait_ms = (GetTime() - t0) * 1000.0;
    TraceLog(LOG_INFO, "INKSTORM: yokai parts %d (waited %.1f ms)", (int)YP_COUNT, bank->wait_ms);
}

void render_yokai_close(RenderState *r)
{
    if (r == NULL) {
        return;
    }
    if (r->yokai.atlas.id != 0) {
        UnloadTexture(r->yokai.atlas);
    }
    memset(&r->yokai, 0, sizeof r->yokai);
}
