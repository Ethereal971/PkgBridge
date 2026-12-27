#pragma once
#include "core.h"
#include "gfx.h"
int ui_init(const uint8_t *regular, const uint8_t *semibold);
void ui_draw(px *canvas, const view *v, const uint8_t *icon_png, float seconds);
