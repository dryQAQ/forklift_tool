include Makefile.Release
checkhost:
	$(CXX) $(CXXFLAGS) -Ihost-check -I../../../src/forklift_nav_deploy/include $(INCPATH) -fsyntax-only ../../../src/forklift_nav_deploy/src/ui/editor_protocol_host.cpp
