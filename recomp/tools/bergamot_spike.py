"""Spike for dx-27 (Auto translate): build Bergamot (bergamot-translator v0.4.5 + marian, sentencepiece, ssplit,
yaml-cpp, pathie, intgemm, onnx sgemm, PCRE2) with the project's zig, no cmake, and link a test exe that translates
stdin lines with a Bergamot model on the calling thread (no worker). Nothing here ships; see TODO.md dx-27.

    bergamot_spike.py setup     clone bergamot-translator, fetch PCRE2, patch aligned.h for Windows
    bergamot_spike.py build     compile every source and link test_translate.exe  (--jobs n, --only substr)
    bergamot_spike.py run <config.yml>   (reads lines from stdin)

Everything lands in dist/smm2-dx_data/work/bergamot-spike. Needs work/zig (run build-helper.cmd once) and git.
A model is Mozilla's Firefox Translations files (model.*.intgemm.alphas.bin, lex.*.s2t.bin, vocab.*.spm) plus a
marian config.yml that names them; see the dx-27 notes in TODO.md.
"""
import hashlib, os, subprocess, sys, time, urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
REPO = TOOLS.parent.parent
HERE = REPO / 'dist' / 'smm2-dx_data' / 'work' / 'bergamot-spike'
SRC = TOOLS / 'bergamot_spike'
BT = HERE / 'bergamot-translator'
M = BT / '3rd_party' / 'marian-dev' / 'src'
T = M / '3rd_party'
ZIG = REPO / 'dist' / 'smm2-dx_data' / 'work' / 'zig' / 'zig.exe'
OBJ = HERE / 'obj'
GEN = HERE / 'gen'
os.environ.setdefault('ZIG_GLOBAL_CACHE_DIR', str(HERE / 'zig-cache'))  # (build.py's own cache when it imports this)
TARGET = 'x86_64-windows-gnu'


def g(base, *pats):
    out = []
    for p in pats:
        out += sorted(base.glob(p))
    return out


def generate():
    (GEN / 'common').mkdir(parents=True, exist_ok=True)
    (GEN / 'intgemm').mkdir(exist_ok=True)
    (GEN / 'common' / 'git_revision.h').write_text('#define GIT_REVISION "spike 2026-12-18"\n')
    (GEN / 'common' / 'build_info.cpp').write_text(
        '#include "common/build_info.h"\n'
        'std::string marian::cmakeBuildOptions() { return ""; }\n'
        'std::string marian::cmakeBuildOptionsAdvanced() { return ""; }\n')
    (GEN / 'pcre2').mkdir(exist_ok=True)
    (GEN / 'common' / 'project_version.h').write_text(
        '#pragma once\n#define PROJECT_VERSION_STRING_FULL "v0.4.5-spike"\n#define PROJECT_VERSION_STRING "0.4.5"\n'
        '#define PROJECT_VERSION_MAJOR 0\n#define PROJECT_VERSION_MINOR 4\n#define PROJECT_VERSION_PATCH 5\n')
    (GEN / 'project_version.h').write_text(
        '#pragma once\n#include <string>\nnamespace marian { namespace bergamot {\n'
        'inline std::string bergamotBuildVersion() { return "v0.4.5-spike"; }\n} }\n')
    (GEN / 'intgemm' / 'intgemm_config.h').write_text(
        '#pragma once\n#define INTGEMM_COMPILER_SUPPORTS_AVX2\n#define INTGEMM_COMPILER_SUPPORTS_AVX512BW\n'
        '#define INTGEMM_COMPILER_SUPPORTS_AVX512VNNI\n')


def sources():
    s = []
    marian = '''common/aliases.cpp common/fastopt.cpp common/version.cpp common/utils.cpp common/logging.cpp
    common/cli_helper.cpp common/cli_wrapper.cpp common/config.cpp common/config_parser.cpp common/config_validator.cpp
    common/options.cpp common/binary.cpp common/io.cpp common/filesystem.cpp common/file_stream.cpp common/file_utils.cpp
    common/signal_handling.cpp common/types.cpp
    data/alignment.cpp data/vocab.cpp data/default_vocab.cpp data/sentencepiece_vocab.cpp data/factored_vocab.cpp
    data/corpus_base.cpp data/corpus.cpp data/corpus_nbest.cpp data/text_input.cpp data/shortlist.cpp
    3rd_party/cnpy/cnpy.cpp 3rd_party/onnx/protobuf/onnx-ml.pb-wrapper.cpp 3rd_party/phf/phf.cc
    tensors/backend.cpp tensors/rand.cpp tensors/tensor.cpp tensors/cpu/device.cpp tensors/cpu/prod.cpp
    tensors/cpu/topk.cpp tensors/cpu/tensor_operators.cpp tensors/cpu/integer_common.cpp
    tensors/cpu/wasm_intgemm_fallback.cpp
    graph/expression_graph.cpp graph/expression_operators.cpp graph/node.cpp graph/node_operators.cpp
    graph/node_initializers.cpp
    onnx/expression_graph_onnx_exporter.cpp onnx/expression_graph_onnx_serialization.cpp
    layers/convolution.cpp layers/generic.cpp layers/loss.cpp layers/weight.cpp
    rnn/cells.cpp rnn/attention.cpp optimizers/clippers.cpp optimizers/optimizers.cpp
    models/model_factory.cpp models/encoder_decoder.cpp models/transformer_stub.cpp
    rescorer/score_collector.cpp embedder/vector_collector.cpp
    translator/beam_search.cpp translator/history.cpp translator/output_collector.cpp translator/output_printer.cpp
    translator/nth_element.cpp translator/helpers.cpp translator/scorers.cpp'''.split()
    s += [M / p for p in marian]
    s += [GEN / 'common' / 'build_info.cpp']
    s += g(T / 'yaml-cpp', '*.cpp', 'contrib/*.cpp')
    s += [x for x in g(T / 'pathie-cpp', 'src/*.cpp') if x.name not in ('pathie_ifstream.cpp', 'pathie_ofstream.cpp')]
    s += [T / 'intgemm' / 'intgemm' / 'intgemm.cc']
    o = T / 'onnxjs' / 'src' / 'wasm-ops'
    s += [o / 'matmul.cpp', o / 'gemm.cpp', o / 'utils' / 'broadcast_utils.cpp', o / 'utils' / 'shape_utils.cpp']
    sp = T / 'sentencepiece' / 'src'
    s += [sp / n for n in '''bpe_model.cc char_model.cc error.cc filesystem.cc init.cc model_factory.cc model_interface.cc
        normalizer.cc case_encoder.cc sentencepiece_processor.cc unigram_model.cc util.cc word_model.cc
        builtin_pb/sentencepiece.pb.cc builtin_pb/sentencepiece_model.pb.cc'''.split()]
    pl = T / 'sentencepiece' / 'third_party'
    s += [pl / 'absl' / 'strings' / 'string_view.cc', pl / 'absl' / 'flags' / 'flag.cc']
    s += g(pl / 'protobuf-lite', '*.cc')
    ss = BT / '3rd_party' / 'ssplit-cpp' / 'src' / 'ssplit'
    s += [ss / 'ssplit.cpp', ss / 'regex.cpp']
    s += [x for x in g(BT / 'src' / 'translator', '*.cpp') if 'threadsafe_batching' not in x.name]
    pc = HERE / 'pcre2-dl' / 'pcre2-10.44' / 'src'
    s += [pc / ('pcre2_%s.c' % n) for n in '''auto_possess chkdint compile config context convert dfa_match error extuni find_bracket
        maketables match match_data newline ord2utf pattern_info script_run serialize string_utils study substitute
        substring tables ucd valid_utf xclass'''.split()]
    s += [GEN / 'pcre2' / 'pcre2_chartables.c']
    return s


DEFS = ['-DWASM_COMPATIBLE_SOURCE', '-DUSE_SSE2', '-DUSE_INTGEMM=1', '-DCOMPILE_CPU=1', '-DUSE_ONNX_SGEMM=1',
        '-DUSE_SENTENCEPIECE=1', '-DCOMPILE_WITHOUT_EXCEPTIONS=0', '-D_USE_INTERNAL_STRING_VIEW', '-DHAVE_PTHREAD=1',
        '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-D_USE_MATH_DEFINES', '-DINTGEMM_CPUID_ENVIRONMENT', '-DMARIAN_SPIKE=1', '-DPROJECT_VERSION="0.4.5"', '-DHAVE_CONFIG_H', '-DPCRE2_CODE_UNIT_WIDTH=8', '-DPCRE2_STATIC', '-DPCRE2_EXPORT=', '-DSUPPORT_UNICODE', '-DLINK_SIZE=2']
INCS = [GEN, GEN / 'spm', GEN / 'pcre2inc', M, T, T / 'sentencepiece', T / 'sentencepiece' / 'third_party' / 'protobuf-lite',
        T / 'sentencepiece' / 'src' / 'builtin_pb', T / 'sentencepiece' / 'src', T / 'intgemm', GEN / 'intgemm',
        T / 'pathie-cpp' / 'include', T / 'yaml-cpp', T / 'onnxjs' / 'src' / 'wasm-ops',
        T / 'onnxjs' / 'deps' / 'eigen', T / 'spdlog', T / 'CLI',
        BT / 'src', BT, BT / '3rd_party' / 'ssplit-cpp' / 'src', BT / '3rd_party' / 'ssplit-cpp' / 'src' / 'ssplit',
        T / 'simd_utils', T / 'zlib', T / 'zstr', T / 'mio']
FLAGS = ['-O2', '-w', '-flax-vector-conversions', '-fno-strict-aliasing', '-msse4.1', '-mssse3']


def obj_of(src):
    return OBJ / (str(src.relative_to(HERE)).replace('\\', '_').replace('/', '_').replace(':', '') + '.o')


def flags_of(src):
    """The compiler driver ('c++' or 'cc') and the flags for one of sources()."""
    c = src.suffix == '.c'
    incs = INCS
    if c or 'pcre2' in src.name:
        incs = [GEN / 'pcre2', HERE / 'pcre2-dl' / 'pcre2-10.44' / 'src', GEN / 'pcre2inc']
    return ('cc' if c else 'cxx'), ([] if c else ['-std=c++17']) + FLAGS + DEFS + ['-I' + fwd(i) for i in incs]


def fwd(p):
    return str(p).replace('\\', '/')


def wrapper_flags():
    """Flags for runtime/translate_bergamot.cpp, which includes Bergamot's headers."""
    return ['-std=c++17'] + FLAGS + DEFS + ['-I' + fwd(i) for i in INCS] + ['-DSMM2DX_BERGAMOT=1']


def is_ready():
    return (BT / 'src').exists() and (HERE / 'pcre2-dl' / 'pcre2-10.44').exists() and (GEN / 'spm' / 'config.h').exists()


def library_units():
    """(source, object, kind, flags) for every file of the Bergamot library, for build.py's incremental compiles."""
    generate()
    out = []
    for s in sources():
        kind, flags = flags_of(s)
        out.append((s, obj_of(s), kind, flags))
    for n in ('stubs.cpp',):
        kind, flags = flags_of(SRC / n)
        out.append((SRC / n, OBJ / (n + '.o'), kind, flags))
    return out


def compile_one(src):
    ext = src.suffix
    o = obj_of(src)
    if o.exists() and o.stat().st_mtime > src.stat().st_mtime:
        return src, o, None
    cmd = [str(ZIG), 'c++' if ext != '.c' else 'cc', '-target', TARGET] + (['-std=c++17'] if ext != '.c' else []) + FLAGS + DEFS
    incs = INCS
    if 'pcre2-dl' in str(src) or 'pcre2' in src.name:
        incs = [GEN / 'pcre2', HERE / 'pcre2-dl' / 'pcre2-10.44' / 'src', GEN / 'pcre2inc']
    for i in incs:
        cmd.append('-I' + str(i))
    cmd += ['-c', str(src), '-o', str(o)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        return src, None, r.stderr
    return src, o, None


PCRE2_URL = 'https://github.com/PCRE2Project/pcre2/releases/download/pcre2-10.44/pcre2-10.44.tar.gz'
PCRE2_SHA = '86b9cb0aa3bcb7994faa88018292bc704cdbb708e785f7c74352ff6ea7d3175b'


def setup():
    import shutil, tarfile
    HERE.mkdir(parents=True, exist_ok=True)
    if not BT.exists():
        subprocess.run(['git', 'clone', '--depth', '1', '--branch', 'v0.4.5', '--recurse-submodules', '--shallow-submodules', '-j8',
                        'https://github.com/browsermt/bergamot-translator', str(BT)], check=True)
    dl = HERE / 'pcre2-dl'
    if not (dl / 'pcre2-10.44').exists():
        dl.mkdir(exist_ok=True)
        tgz = dl / 'pcre2.tar.gz'
        urllib.request.urlretrieve(PCRE2_URL, tgz)
        if hashlib.sha256(tgz.read_bytes()).hexdigest() != PCRE2_SHA:
            raise SystemExit('pcre2 checksum mismatch')
        with tarfile.open(tgz) as t:
            t.extractall(dl, filter="data")
    # the Windows fix: aligned.h uses posix_memalign unless _MSC_VER
    ah = BT / 'src' / 'translator' / 'aligned.h'
    t = ah.read_text()
    if '_MSC_VER' in t:
        ah.write_text(t.replace('#ifdef _MSC_VER\n      mem_', '#ifdef _WIN32\n      mem_')
                       .replace('#ifdef _MSC_VER\n      _aligned_free', '#ifdef _WIN32\n      _aligned_free'))
    src = HERE / 'pcre2-dl' / 'pcre2-10.44' / 'src'
    (GEN / 'pcre2').mkdir(parents=True, exist_ok=True)
    (GEN / 'pcre2inc').mkdir(exist_ok=True)
    (GEN / 'spm').mkdir(exist_ok=True)
    shutil.copy(src / 'config.h.generic', GEN / 'pcre2' / 'config.h')
    shutil.copy(src / 'pcre2.h.generic', GEN / 'pcre2' / 'pcre2.h')
    shutil.copy(src / 'pcre2.h.generic', GEN / 'pcre2inc' / 'pcre2.h')
    shutil.copy(src / 'pcre2_chartables.c.dist', GEN / 'pcre2' / 'pcre2_chartables.c')
    (GEN / 'spm' / 'config.h').write_text('#pragma once\n#define PACKAGE_STRING "sentencepiece"\n#define VERSION "spike"\n')


def link(objs):
    flags = FLAGS + DEFS + ['-I' + str(i) for i in INCS] + ['-std=c++17']
    extra = []
    for n in ('test_translate.cpp', 'stubs.cpp'):
        o = OBJ / (n + '.o')
        r = subprocess.run([str(ZIG), 'c++', '-target', TARGET] + flags + ['-c', str(SRC / n), '-o', str(o)],
                           capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(r.stderr[-2000:])
        extra.append(str(o))
    exe = HERE / 'test_translate.exe'
    r = subprocess.run([str(ZIG), 'c++', '-target', TARGET, '-O2', '-o', str(exe)] + extra + [str(o) for o in objs]
                       + ['-lshlwapi', '-lws2_32', '-lshell32', '-ladvapi32'], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(r.stderr[-2000:])
    print('linked', exe, exe.stat().st_size, 'bytes')


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'build'
    if cmd == 'setup':
        return setup()
    if cmd == 'run':
        cfg = Path(sys.argv[2]).resolve()
        return subprocess.run([str(HERE / 'test_translate.exe'), str(cfg)], cwd=cfg.parent).returncode
    only = None
    jobs = os.cpu_count() or 4
    a = sys.argv[1:]
    if '--only' in a:
        only = a[a.index('--only') + 1]
    if '--jobs' in a:
        jobs = int(a[a.index('--jobs') + 1])
    OBJ.mkdir(exist_ok=True)
    generate()
    srcs = [s for s in sources() if (only is None or only in str(s))]
    missing = [s for s in srcs if not s.exists()]
    for m in missing:
        print('MISSING', m)
    srcs = [s for s in srcs if s.exists()]
    t0 = time.time()
    bad = []
    with ThreadPoolExecutor(jobs) as ex:
        for src, o, err in ex.map(compile_one, srcs):
            if err:
                bad.append(src)
                lines = [l for l in err.splitlines() if 'error' in l][:2]
                print('FAIL', src.relative_to(HERE))
                for l in lines:
                    print('   ', l[:300])
    print('%d sources, %d failed, %.0fs' % (len(srcs), len(bad), time.time() - t0))
    if not bad and only is None:
        link([OBJ / (str(x.relative_to(HERE)).replace('\\', '_').replace('/', '_').replace(':', '') + '.o') for x in srcs])


if __name__ == '__main__':
    main()
