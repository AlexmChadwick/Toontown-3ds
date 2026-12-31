#pragma once

#include "citro2d.h"

struct ContrastFill {
    float left = 0, top = 0, right = 0, bottom = 0;
    u32 color = 0;
};

struct ContrastLabel {
    float left = 0, top = 0, right = 0, bottom = 0;
    u32 color = 0;
    char str[128] = {};
};

constexpr int kMaxFills = 4096;
constexpr int kMaxLabels = 512;

extern ContrastFill gFills[kMaxFills];
extern ContrastLabel gLabels[kMaxLabels];
extern int gFillCount;
extern int gLabelCount;

void resetDrawLog();
const ContrastLabel* findLabel(const char* str);
u32 backgroundAt(float x, float y);
double contrastRatio(u32 fg, u32 bg);
void assertPair(const char* name, u32 fg, u32 bg, double minRatio = 4.5);
void assertLabelContrast(const char* str, u32 expectFg, u32 expectBg);
