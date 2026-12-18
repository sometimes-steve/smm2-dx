// Spike: translate stdin lines with a Bergamot model, no worker threads (BlockingService).
#include <chrono>
#include <iostream>
#include <string>
#include "translator/parser.h"
#include "translator/response.h"
#include "translator/response_options.h"
#include "translator/service.h"
#include "translator/translation_model.h"
using namespace marian::bergamot;
int main(int argc, char** argv) {
  if (argc < 2) { std::cerr << "usage: test_translate config.yml < lines\n"; return 2; }
  auto t0 = std::chrono::steady_clock::now();
  BlockingService::Config sc;
  BlockingService service(sc);
  auto options = parseOptionsFromFilePath(argv[1]);
  auto model = std::make_shared<TranslationModel>(options);
  auto t1 = std::chrono::steady_clock::now();
  std::cerr << "model load ms: " << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() << "\n";
  std::string line;
  while (std::getline(std::cin, line)) {
    std::vector<std::string> in{line};
    std::vector<ResponseOptions> ro(1);
    auto a = std::chrono::steady_clock::now();
    auto out = service.translateMultiple(model, std::move(in), ro);
    auto b = std::chrono::steady_clock::now();
    std::cout << out[0].target.text << "\n";
    std::cerr << "  (" << std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count() << " ms)\n";
  }
  return 0;
}
