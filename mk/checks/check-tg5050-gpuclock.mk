CHECKS += check-tg5050-gpuclock
#| the TG5050's GPU clocks as `tg5050-fand` changes them (tools/tg5050-gpuclock.h), against a
#| stand-in GPU that hangs as the real one does when its clock's source changes while it sleeps: the
#| GPU is awake for every change and free to sleep after it, and one that can't be kept awake keeps
#| its clocks
