# Pinned RARLAB UnRAR library build, with its internal RAR5 workers enabled.
UNRAR_ARCHIVE := downloads/unrarsrc-7.2.3.tar.gz
UNRAR_DIR := $(BUILD_DIR)/unrar-src
UNRAR_STAMP := $(UNRAR_DIR)/.wfm-prepared
UNRAR_PATCH := patches/unrar-7.2.3-wfm.patch
UNRAR_NAMES := rar strlist strfn pathfn smallfn global file filefn filcreat \
  archive arcread unicode system crypt crc rawread encname resource match \
  timefn rdwrfn consio options errhnd rarvm secpassword rijndael getbits \
  sha1 sha256 blake2s hash extinfo extract volume list find unpack headers \
  threadpool rs16 cmddata ui largepage filestr scantree dll qopen
UNRAR_OBJECTS := $(addprefix $(BUILD_DIR)/unrar/,$(addsuffix .o,$(UNRAR_NAMES)))
ENGINE_OBJECTS += $(UNRAR_OBJECTS)
UNRAR_FLAGS := -std=c++11 -O2 -fno-rtti -ffunction-sections -fdata-sections -pthread \
  -Wno-logical-op-parentheses -Wno-switch -Wno-dangling-else \
  -D_UNIX -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -DRARDLL -DRAR_SMP \
  -DWFM_UNRAR_UTF8 -DWFM_UNRAR_THREADS=4

.PHONY: check-unrar
check-unrar:

# Check the cached archive even on an otherwise up-to-date build. The script
# preserves the stamp timestamp when inputs match, avoiding needless compiles.
$(UNRAR_STAMP): check-unrar PrepareUnrar.py $(UNRAR_PATCH) UNRAR-LICENSE.txt
	python3 PrepareUnrar.py --archive $(UNRAR_ARCHIVE) --source $(UNRAR_DIR) \
	  --patch $(UNRAR_PATCH) --license UNRAR-LICENSE.txt

$(UNRAR_OBJECTS): $(BUILD_DIR)/unrar/%.o: $(UNRAR_STAMP) UnrarObjects.mk
	@mkdir -p $(dir $@)
	$(CXX) $(UNRAR_FLAGS) -MMD -MP -c $(UNRAR_DIR)/$*.cpp -o $@

$(BUILD_DIR)/engine/WfmUnrar.o: $(UNRAR_STAMP)
$(BUILD_DIR)/engine/WfmUnrar.o: CPPFLAGS += -I$(UNRAR_DIR)
$(BUILD_DIR)/engine/WfmUnrar.o $(BUILD_DIR)/engine/WfmEngine.o: WfmUnrar.h

-include $(wildcard $(UNRAR_OBJECTS:.o=.d))
