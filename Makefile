.DEFAULT_GOAL := help
.PHONY: help dev-setup dev build test lint format clean package release print-clang-format-version

NX := npx nx
VERSION = $(shell node -p "require('./package.json').version")
CLANG_FORMAT_VERSION := 23.1.5

# Ninja everywhere except Windows, where CMake picks the newest Visual Studio.
ifneq ($(OS),Windows_NT)
export CMAKE_GENERATOR ?= Ninja
endif
export NX_NO_CLOUD := true

help: ## List the targets
	@awk 'BEGIN {FS = ":.*## "} /^[a-z-]+:.*## / {printf "  \033[36m%-10s\033[0m %s\n", $$1, $$2}' $(MAKEFILE_LIST)

dev-setup: ## Install dependencies and git hooks, and check the toolchain
	npm ci
	git config core.hooksPath .githooks
	@for tool in cmake ninja clang-format; do \
		command -v $$tool >/dev/null || echo "warning: $$tool is not installed"; \
	done
	@clang-format --version 2>/dev/null | grep -q "version $(CLANG_FORMAT_VERSION)" || \
		echo "warning: lint expects clang-format $(CLANG_FORMAT_VERSION); other versions may format differently (pipx install clang-format==$(CLANG_FORMAT_VERSION))"

dev: build ## Build and run notch; pass arguments with ARGS="..."
	./build/debug/notch $(ARGS)

build: ## Build notch and its tests (debug)
	$(NX) run notch:build

test: ## Run every test
	$(NX) run notch:test

lint: ## Check formatting
	$(NX) run notch:lint

format: ## Format every source file
	$(NX) run notch:format

clean: ## Remove build output and caches
	rm -rf build dist .nx/cache .nx/workspace-data

package: ## Build a release binary and archive it in dist/
	$(NX) run notch:package --skip-nx-cache

release: package ## Upload the archive to the GitHub release of this version (run by CI)
	gh release upload "v$(VERSION)" $$(ls dist/*.tar.gz dist/*.zip dist/*.sha256 2>/dev/null) --clobber

print-clang-format-version:
	@echo $(CLANG_FORMAT_VERSION)
