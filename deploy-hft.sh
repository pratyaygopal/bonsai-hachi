#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

usage() { echo 'Usage: ./deploy-hft.sh [--tokens N|max | --smoke | --prepare]'; }
mode=chat
limit=128
case ${1:-} in
    ''|deploy) ;;
    --tokens)
        (( $# == 2 )) || { usage >&2; exit 2; }
        limit=${2:-}
        if [[ $limit != max ]]; then
            if [[ ! $limit =~ ^[1-9][0-9]{0,4}$ ]] || (( limit > 32768 )); then
                echo 'Use --tokens with 1–32768 or max.' >&2
                exit 2
            fi
        fi
        shift ;;
    --prepare|--smoke) mode=${1#--} ;;
    --help|-h) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac
(( $# <= 1 )) || { usage >&2; exit 2; }

(cd artifacts/u55c && sha256sum -c bonsai_hbm.xclbin.sha256)
bdf=${BONSAI_HFT_BDF:-0000:83:00.1}
if [[ $mode != prepare ]]; then
    interface=/sys/bus/pci/devices/$bdf/interface_uuids
    if [[ ! -r $interface ]] || ! grep -Fxiq b7ac1abe1e3e1cb686d5a81232452676 "$interface"; then
        echo "Expected U55C shell interface unavailable at $bdf. Run on hft03 or set BONSAI_HFT_BDF to the assigned PCIe user function." >&2
        exit 1
    fi
    export XILINX_XRT=${XILINX_XRT:-/opt/xilinx/xrt}
    export LD_LIBRARY_PATH="$XILINX_XRT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    if ! command -v "${CXX:-g++}" >/dev/null || [[ ! -r $XILINX_XRT/include/xrt/xrt_device.h ]]; then
        echo 'The card host needs a C++17 compiler and XRT development headers. Set XILINX_XRT if installed elsewhere.' >&2
        exit 1
    fi
fi

mkdir -p build/u55c build/small
exec 9>build/u55c/deployment.lock
flock 9
python=${PYTHON:-python3}
model_receipt="$PWD/small/u55c/model.sha256"
(
    work=$(mktemp -d "$PWD/build/u55c/prepare.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    install_local() {
        # Some lab Python installations omit pip and venv.
        local pip_path=
        if ! "$python" -m pip --version >/dev/null 2>&1; then
            pip_path="$work/pip.whl"
            if [[ ! -f $pip_path ]]; then
                curl -fLsS --retry 3 https://files.pythonhosted.org/packages/44/3c/d717024885424591d5376220b5e836c2d5293ce2011523c9de23ff7bf068/pip-25.3-py3-none-any.whl -o "$pip_path"
                printf '%s  %s\n' 9655943313a94722b7774661c21049070f6bbb0a1516bf02f7c8d5d9201514cd "$pip_path" | sha256sum -c
            fi
        fi
        PYTHONPATH=$pip_path "$python" -m pip --disable-pip-version-check install --only-binary=:all: "$@"
    }
    if ! (cd build/small && sha256sum --status -c "$model_receipt" 2>/dev/null); then
        "$python" -c 'import sys; sys.exit(0 if (3, 10) <= sys.version_info[:2] <= (3, 12) else "Model preparation needs Python 3.10–3.12. Set PYTHON to its executable.")'
        echo 'Fetching the pinned Bonsai checkpoint and GGUF reader.'
        ./small/fetch.sh
        ./fetch.sh llama
        source sources.env
        tar xzf assets/llama-cpp.tar.gz -C "$work" "llama.cpp-$LLAMA_REV/gguf-py/gguf"
        install_local --target "$work/packages" 'numpy==1.26.4' tqdm pyyaml requests
        echo 'Packing and verifying the 32K model.'
        BONSAI_GGUF_PY="$work/llama.cpp-$LLAMA_REV/gguf-py" PYTHONPATH="$work/packages" "$python" -S small/pack.py
    fi
    (cd build/small && sha256sum -c "$model_receipt")
    if [[ $mode != smoke ]] && ! sha256sum --status -c build/u55c/chat-tokenizer.sha256 2>/dev/null; then
        echo 'Building the chat tokenizer from the pinned llama.cpp source.'
        ./fetch.sh llama
        if ! command -v cmake >/dev/null || ! command -v ninja >/dev/null; then
            tools_dir="$PWD/build/u55c/chat-build-tools"
            if [[ ! -d $tools_dir ]]; then
                install_local --target "$work/tools" 'cmake==3.31.6' 'ninja==1.11.1.4'
                mv "$work/tools" "$tools_dir"
            fi
            export PATH="$tools_dir/cmake/data/bin:$tools_dir/bin:$PATH"
        fi
        ./build.sh tokenizer
        sha256sum build/small/tokens small/tokens.cpp small/host-build.sh build.sh sources.env > "$work/tokenizer.sha256"
        mv "$work/tokenizer.sha256" build/u55c/chat-tokenizer.sha256
    fi
)
if [[ $mode == prepare ]]; then
    echo 'Bonsai image, model and chat tokenizer ready.'
    exit 0
fi

./small/u55c/host-build.sh
echo "Loading Bonsai on $bdf and generating two tokens from ID 16."
ids=$(BONSAI_XRT_DEVICE="$bdf" build/small/xrt-runner \
    artifacts/u55c/bonsai_hbm.xclbin build/small/weights.bin 2 16)
if [[ $ids != '25 16' ]]; then
    echo "Smoke test failed on $bdf. Expected IDs '25 16', received '$ids'." >&2
    exit 1
fi
echo "PASS Bonsai on $bdf generated $ids"
if [[ $mode == chat ]]; then
    echo "Chat ready. Reply limit: $limit tokens. Type /clear to reset or /exit to quit."
    export BONSAI_XRT_DEVICE="$bdf"
    exec "$python" small/demo.py --u55c artifacts/u55c/bonsai_hbm.xclbin --tokens "$limit" chat
fi
