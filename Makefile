# ====================================================================
# Makefile for smpeq (C++ rewrite)
# Compatible with z/OS UNIX /bin/make and GNU make
# ====================================================================

CXX      = xlC
MACLIB   = SYS1.MACLIB
VERSION  = 0.1.0
PREFIX   = /usr/local
BINDIR   = $(PREFIX)/bin
DOCDIR   = $(PREFIX)/share/smpeq
CXXFLAGS = -O2 -qlanglvl=extended0x -I"//'$(MACLIB)'" -DSMPEQ_VERSION=\"$(VERSION)\" -DSMPEQ_DOCDIR=\"$(DOCDIR)\"

TARGET   = smpeq
DISTDIR  = dist
OBJDIR   = $(DISTDIR)/obj
OBJS     = $(OBJDIR)/main.o $(OBJDIR)/gimapi.o $(OBJDIR)/filter.o $(OBJDIR)/output.o
ARCHIVE  = $(TARGET)-v$(VERSION)-zos.pax
DOCS     = LICENSE README.md
TXTDOCS  = docs/help.txt docs/filters.txt docs/completion.zsh

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) -o $@ $(OBJS)
	chtag -b $@

$(OBJS): Makefile

$(OBJDIR)/main.o: main.cpp gimapi.hpp filter.hpp output.hpp
	mkdir -p $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c main.cpp -o $@

$(OBJDIR)/gimapi.o: gimapi.cpp gimapi.hpp
	mkdir -p $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c gimapi.cpp -o $@

$(OBJDIR)/filter.o: filter.cpp filter.hpp gimapi.hpp
	mkdir -p $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c filter.cpp -o $@

$(OBJDIR)/output.o: output.cpp output.hpp gimapi.hpp
	mkdir -p $(OBJDIR)
	$(CXX) $(CXXFLAGS) -c output.cpp -o $@

dist: $(TARGET)
	rm -f $(DISTDIR)/*.pax
	mkdir -p $(DISTDIR) $(DISTDIR)/docs
	cp $(TARGET) $(DISTDIR)/$(TARGET)
	chtag -b $(DISTDIR)/$(TARGET)
	cp $(DOCS) $(DISTDIR)/
	cp $(TXTDOCS) $(DISTDIR)/docs/
	(cd $(DISTDIR) && pax -wvf $(ARCHIVE) -x os390 $(TARGET) $(DOCS) docs)
	rm -rf $(DISTDIR)/$(TARGET) $(DISTDIR)/LICENSE $(DISTDIR)/README.md $(DISTDIR)/docs

install: $(TARGET)
	mkdir -p $(BINDIR) $(DOCDIR)
	cp $(TARGET) $(BINDIR)/
	chtag -b $(BINDIR)/$(TARGET)
	cp docs/help.txt $(DOCDIR)/
	chtag -t -c IBM-1047 $(DOCDIR)/help.txt
	cp docs/filters.txt $(DOCDIR)/
	chtag -t -c IBM-1047 $(DOCDIR)/filters.txt
	cp docs/completion.zsh $(DOCDIR)/
	chtag -t -c IBM-1047 $(DOCDIR)/completion.zsh

clean:
	rm -f *.o $(TARGET)
	rm -rf $(DISTDIR)

.PHONY: all dist install clean
