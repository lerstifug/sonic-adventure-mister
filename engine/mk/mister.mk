# The MiSTer's second program, play-vr2, which draws by Pinedra SPEC VR2, the
# core that is a PowerVR2 (engine/mister/vr2.cpp). It is play but for the
# raster, the window, the backend, which leaves the sort of what blends to the
# core, and play.c, whose drawer thread has the ARM's other core. native.mk
# reads this for NATIVE_HOST=arm32, and what it holds compiles nothing of the
# game again
NATIVE_VR2 := $(NATIVE)/vr2
NATIVE_VR2_OBJ := $(filter-out $(NATIVE)/pc/backend.o $(NATIVE)/pc/scene.o $(NATIVE)/gles/window.o $(NATIVE)/mister/% $(NATIVE)/obj/engine/sa1/play.o,$(NATIVE_PLAY_OBJ)) \
	$(patsubst %,$(NATIVE_VR2)/%.o,play backend scene core vr2 window)
NATIVE_VR2_CXX = $(NATIVE_CXX) -DSA_VR2 $(ENGINE_CXXFLAGS) -O2 -I$(ENGINE_INCLUDE) -Iengine/sa1 -Iengine/runtime \
	-Iengine/pc -Iengine/gles -isystem $(PINEDRA_SDK)/include
$(NATIVE_VR2)/play.o: engine/sa1/play.c $(NATIVE)/obj/engine/sa1/play.o engine/mk/mister.mk
	@$(call status,native,$<)
	$(Q)mkdir -p $(@D)
	$(Q)$(NATIVE_CC) $(NATIVE_PLAY_CFLAGS) -DSA_HANDHELD -c -o $@ $<
# The loops over a picture's corners take NEON, whose rounding is its own, as
# nothing the game reads comes from them
$(NATIVE_VR2)/scene.o $(NATIVE_VR2)/vr2.o: NATIVE_VR2_FAST := -O3 -mfpu=neon-vfpv3 -ffast-math -fno-finite-math-only
$(patsubst %,$(NATIVE_VR2)/%.o,backend scene): $(NATIVE_VR2)/%.o: engine/pc/%.cpp $(REPLAY_DEPS) $(NATIVE_NEEDS) engine/mk/mister.mk
	@$(call status,c++,$<)
	$(Q)mkdir -p $(@D)
	$(Q)$(NATIVE_VR2_CXX) $(NATIVE_VR2_FAST) -c -o $@ $<
$(NATIVE_VR2)/%.o: engine/mister/%.cpp engine/mister/core.h $(REPLAY_DEPS) $(NATIVE_NEEDS) engine/mk/mister.mk
	@$(call status,c++,$<)
	$(Q)mkdir -p $(@D)
	$(Q)$(NATIVE_VR2_CXX) $(NATIVE_VR2_FAST) -c -o $@ $<
$(NATIVE)/play-vr2: $(NATIVE_LINK_OBJ) $(NATIVE_VR2_OBJ) $(NATIVE_LINKED)
	@$(call status,link,$@)
	$(Q)$(NATIVE_CC) $(NATIVE_ARCH) $(NATIVE_SYSTEM) $(NATIVE_LINK_FLAGS) -o $@ $(filter %.o,$^) $(NATIVE_PLAY_LIBS) \
		$(NATIVE_STDCXX) -lm $(NATIVE_CRT_END)
