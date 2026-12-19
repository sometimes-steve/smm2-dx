// Auto translate (dx-27, Experimental): translating other makers' text on this PC with Bergamot (the engine Firefox's built-in translation uses),
// in the runtime itself: no worker process and no online service for the text, so nothing the player reads leaves the PC. The models are
// Mozilla's Firefox Translations models, downloaded on demand (the only thing fetched: runtime/translate_manifest.h pins every file by its
// sha256 and size, tools/gen_translate_manifest.py writes it) into translate\<pair>\ in the data root (e.g. translate\jaen).
// Built only with `build-helper.cmd --translate` (runtime/translate_bergamot.cpp); without it translate_built_in() is false and nothing else
// here does anything.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

bool translate_built_in(void);

typedef struct {
    bool busy;                          // a model is being downloaded or loaded (the menu shows its spinning circle)
    unsigned long long done, total;     // bytes of the download so far and in all (0: not downloading)
    char text[160];                     // what it is doing, or which model is ready
    char error[200];                    // "" or why it stopped
} TranslateStatus;
void translate_status(TranslateStatus *s);

// Auto Translate was switched on: gets the first model for the language ready in the background (downloads it when it is not there, then
// loads it) and forgets an earlier failure. Returns at once.
void translate_enable(void);

// The models on this PC: their size in bytes (0 when none), and deleting them (false while one is being fetched or loaded). Auto Translate
// fetches a model again the next time it needs one.
unsigned long long translate_model_bytes(void);
bool translate_clear(void);

// Counts up whenever a model becomes ready: text that was not translated before is worth asking about again.
unsigned translate_epoch(void);

// For showing other makers' text: translate `in` into the language set in Settings > General > Language (now: Japanese to English only). True only when there
// is a translation that differs from the text (out). Never blocks on a download or a load: it starts the model of the text's language in the
// background and says false until it is ready (translate_epoch changes then). False too when Auto Translate is off, no model fits the text's
// script, or it failed.
bool translate_for_display(const char *in, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
