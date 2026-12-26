CXX ?= clang++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -I/opt/homebrew/include -Iimgui -Iimgui/backends
LDFLAGS ?= -L/opt/homebrew/lib -lglfw -framework OpenGL -framework Cocoa -framework IOKit -framework CoreVideo -Wl,-rpath,/opt/homebrew/lib

IMGUI_SRC = imgui/imgui.cpp imgui/imgui_draw.cpp imgui/imgui_tables.cpp imgui/imgui_widgets.cpp \
            imgui/backends/imgui_impl_glfw.cpp imgui/backends/imgui_impl_opengl3.cpp

all: shapes

shapes: main.cpp gl_api.h shaders.h $(IMGUI_SRC) $(wildcard imgui/*.h imgui/backends/*.h)
	$(CXX) $(CXXFLAGS) main.cpp $(IMGUI_SRC) -o shapes $(LDFLAGS)

clean:
	rm -f shapes

.PHONY: all clean
