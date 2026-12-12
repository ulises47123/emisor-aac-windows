# Compila solo la parte del codificador de fdk-aac como biblioteca estática.
FDK := ../terceros/fdk-aac/cpp
DIRS := libAACenc libFDK libMpegTPEnc libPCMutils libSACenc libSBRenc libSYS
SRC := $(foreach d,$(DIRS),$(wildcard $(FDK)/$(d)/src/*.cpp))
OBJ := $(patsubst $(FDK)/%.cpp,obj-fdk/%.o,$(SRC))
INC := $(foreach d,$(DIRS),-I$(FDK)/$(d)/include)
CXXFLAGS := -O2 -fno-exceptions -fno-rtti -w $(INC)

libfdk-aac.a: $(OBJ)
	ar rcs $@ $^

obj-fdk/%.o: $(FDK)/%.cpp
	@mkdir -p $(dir $@)
	g++ $(CXXFLAGS) -c $< -o $@
