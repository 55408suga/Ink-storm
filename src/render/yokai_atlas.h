#ifndef INK_RENDER_YOKAI_ATLAS_H
#define INK_RENDER_YOKAI_ATLAS_H

#include "render_internal.h"

/* 部品の絵を別スレッドで描き始め、render_yokai_init で待って転送する。
 * begin の戻り値は init に必ず渡し、init が解放する。NULL なら筆描画プリミティブで代わりに描く */
typedef struct YokaiLoad YokaiLoad;
YokaiLoad *render_yokai_load_begin(const RenderOptions *opt);
void render_yokai_init(RenderState *r, YokaiLoad *load);
void render_yokai_close(RenderState *r);

#endif
