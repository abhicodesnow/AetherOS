# Optional project-local tools take precedence over system packages.
ifneq ($(wildcard .tools/usr/bin),)
export PATH := $(CURDIR)/.tools/usr/bin:$(PATH)
export LD_LIBRARY_PATH := $(CURDIR)/.tools/usr/lib/x86_64-linux-gnu$(if $(LD_LIBRARY_PATH),:$(LD_LIBRARY_PATH))
endif

.PHONY: all run desktop debug test test-workspace test-model bench demo package clean
all:
	cmake -S . -B build -G Ninja
	cmake --build build

run: all
	python3 tools/qemu.py

desktop: all
	python3 tools/qemu.py --desktop

debug: all
	python3 tools/qemu.py --debug

test: all
	clang++ -std=c++20 -Wall -Wextra -Werror -Ikernel -Iinclude tests/core.cpp -o build/core-test
	build/core-test
	clang++ -std=c++20 -Wall -Wextra -Werror -Iuserspace tests/wasm.cpp userspace/wasm/interpreter.cpp -o build/wasm-test
	build/wasm-test
	python3 tests/intent_bridge.py
	python3 tests/files.py
	python3 tests/package_commands.py
	python3 tests/boot.py
	python3 tests/session.py

test-workspace: all
	python3 tests/workspace_session.py

test-model: all
	python3 tests/model.py

bench: all
	python3 tests/bench.py
	python3 tools/report.py

demo: all
	python3 tools/record.py

package: all
	python3 tools/package.py

clean:
	rm -rf build
