// The Debug page's graphs, numbers and the on-screen graph (ui/debug_rows.c).
#pragma once
#include "ui/ig.h"

void debug_graphs(void);       // inside the Debug page (option rows): frame time, frame rate and memory, each in a section
void debug_stats_rows(void);   // a section of the numbers of the last benchmark (else of the last minute of play)
void debug_hint_rows(void);    // a section with what the numbers may mean
// The small graph in the top right corner (Debug > Show Performance Graph): below *top_y, which it moves down past itself
void debug_overlay(ImVec2 display, float scale, float *top_y);
// The box at the top while a benchmark runs
void debug_capture_box(ImVec2 display, float scale);
