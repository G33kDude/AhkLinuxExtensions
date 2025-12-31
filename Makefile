SRCDIR = .
DLLS   = wine.dll

wine_dll_MODULE    = wine.dll
wine_dll_C_SRCS    = wine.c
wine_dll_OBJS      = $(wine_dll_C_SRCS:.c=.o) x11loop.o
wine_dll_LDFLAGS   = -shared $(wine_dll_MODULE:.dll=.spec)
wine_dll_LIBRARIES = X11 Xtst pthread xdo ffi

CC = winegcc

all: $(wine_dll_MODULE).so

.c.o:
	$(CC) -c -fPIC -o $@ $<

x11loop.o: x11loop.c
	gcc -c -fPIC -o $@ $<

$(wine_dll_MODULE).so: $(wine_dll_OBJS) $(wine_dll_MODULE:.dll=.spec)
	$(CC) $(wine_dll_LDFLAGS) -o $@ $(wine_dll_OBJS) $(wine_dll_LIBRARIES:%=-l%)

clean:
	rm -f *.o *.so
