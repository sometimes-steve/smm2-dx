// Spike stubs: vocabulary training and PCRE2 JIT are not needed to translate.
#include "sentencepiece_trainer.h"
extern "C" int pcre2_jit_compile_8(void*, unsigned int) { return -1; }
namespace sentencepiece {
util::Status SentencePieceTrainer::Train(absl::string_view, SentenceIterator*, std::string*) {
  return util::Status(util::StatusCode::kInternal, "training is not built in");
}
}
