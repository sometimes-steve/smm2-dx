// Auto translate (dx-27, Experimental): Bergamot in the runtime (runtime/translate.h). BlockingService runs on the calling thread: no worker
// threads and nothing running between translations. Built only with `build-helper.cmd --translate`; tools/bergamot_spike.py builds the library.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <windows.h>

#include "translator/parser.h"
#include "translator/response.h"
#include "translator/response_options.h"
#include "translator/service.h"
#include "translator/translation_model.h"

using namespace marian::bergamot;

namespace {
std::unique_ptr<BlockingService> g_service;
std::shared_ptr<TranslationModel> g_model;

// the first file in dir whose name starts with `prefix` and ends with `suffix`, as a path with forward slashes ("" when none)
std::string find_file(const std::string &dir, const char *prefix, const char *suffix) {
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return "";
  std::string found;
  do {
    std::string n = fd.cFileName;
    size_t sl = strlen(suffix);
    if (n.rfind(prefix, 0) == 0 && n.size() >= sl && n.compare(n.size() - sl, sl, suffix) == 0) {
      found = dir + "/" + n;
      break;
    }
  } while (FindNextFileA(h, &fd));
  FindClose(h);
  return found;
}

void fail(char *err, size_t cap, const std::string &m) { snprintf(err, cap, "%s", m.c_str()); }
}  // namespace

extern "C" bool bergamot_load(const char *dir_in, char *err, size_t errcap) {
  try {
    std::string dir = dir_in;
    for (char &c : dir) if (c == '\\') c = '/';
    std::string model = find_file(dir, "model.", ".bin");
    std::string lex = find_file(dir, "lex.", ".bin");
    std::string vocab = find_file(dir, "vocab.", ".spm");
    std::string svocab = vocab, tvocab = vocab;
    if (vocab.empty()) {
      svocab = find_file(dir, "srcvocab.", ".spm");
      tvocab = find_file(dir, "trgvocab.", ".spm");
    }
    if (model.empty() || lex.empty() || svocab.empty() || tvocab.empty()) {
      fail(err, errcap, "The folder needs model.*.bin, lex.*.bin and vocab.*.spm (or srcvocab / trgvocab).");
      return false;
    }
    std::string cfg =
        "beam-size: 1\nnormalize: 1.0\nword-penalty: 0\nmax-length-break: 128\nmini-batch-words: 1024\nworkspace: 128\n"
        "max-length-factor: 2.0\nskip-cost: true\ncpu-threads: 0\nquiet: true\nquiet-translation: true\n"
        "gemm-precision: int8shiftAlphaAll\nalignment: soft\n"
        "models:\n  - " + model + "\nvocabs:\n  - " + svocab + "\n  - " + tvocab + "\nshortlist:\n  - " + lex + "\n  - false\n";
    if (!g_service) g_service.reset(new BlockingService(BlockingService::Config()));
    g_model.reset();
    auto options = parseOptionsFromString(cfg, /*validate=*/false);
    g_model = std::make_shared<TranslationModel>(options);
    return true;
  } catch (const std::exception &e) {
    g_model.reset();
    fail(err, errcap, std::string("The model did not load: ") + e.what());
  } catch (...) {
    g_model.reset();
    fail(err, errcap, "The model did not load.");
  }
  return false;
}

extern "C" bool bergamot_run(const char *in, char *out, size_t cap, double *ms, char *err, size_t errcap) {
  if (!g_model) {
    fail(err, errcap, "No model is loaded.");
    return false;
  }
  try {
    auto a = std::chrono::steady_clock::now();
    std::vector<std::string> src{in};
    std::vector<ResponseOptions> ro(1);
    auto res = g_service->translateMultiple(g_model, std::move(src), ro);
    if (ms) *ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
    snprintf(out, cap, "%s", res[0].target.text.c_str());
    return true;
  } catch (const std::exception &e) {
    fail(err, errcap, std::string("Translation failed: ") + e.what());
  } catch (...) {
    fail(err, errcap, "Translation failed.");
  }
  return false;
}

extern "C" void bergamot_unload(void) { g_model.reset(); }
