.PHONY: pendant-build pendant-flash pendant-tidy pendant-lint

PENDANT_APP := $(CURDIR)/pendant
PENDANT_BUILD := $(CURDIR)/.build/pendant
PENDANT_ZEPHYR_BOARD := esp32c3_supermini/esp32c3
PENDANT_SOURCES = $(shell find $(PENDANT_APP) -name '*.cpp' -o -name '*.hpp')
CPP_SOURCES += $(PENDANT_SOURCES)
CLEAN_DIRS += $(PENDANT_BUILD)

pendant-build:
	$(ZEPHYR_ENV) west build -b $(PENDANT_ZEPHYR_BOARD) -d $(PENDANT_BUILD) $(PENDANT_APP) -p auto --sysbuild -- \
		-DSB_CONFIG_BOOTLOADER_MCUBOOT=y $(SIGN_CMAKE_ARGS)

pendant-flash:
	$(ZEPHYR_ENV) west flash -d $(PENDANT_BUILD) $(if $(ESP_DEVICE),--esp-device $(ESP_DEVICE))

pendant-tidy:
	@test -d $(PENDANT_BUILD)/pendant || (echo "pendant is not built" && exit 1)
	python3 scripts/gen_tidy_db.py $(PENDANT_BUILD)/pendant $(TIDY_DB)/pendant/compile_commands.json
	$(call tidy_run,$(TIDY_DB)/pendant,--config-file=$(PENDANT_APP)/.clang-tidy)

pendant-lint: pendant-tidy
	clang-format --dry-run --Werror $(PENDANT_SOURCES)
	@! grep -nE '.{$(shell expr $(MAX_LINE_LENGTH) + 1)}' $(PENDANT_SOURCES)
