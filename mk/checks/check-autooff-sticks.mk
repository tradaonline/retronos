CHECKS += check-autooff-sticks
#| a stick pushed is somebody there for Auto Off (src/zyperdraw.c's idle_due, src/inengine.h's
#| `ie_sticks_pushed`) on the screens that read the sticks as they are, where no push is a button:
#| the real launcher in desk mode's dummy window as the R36S with Auto Off at 5 s, MENU > System >
#| Sticks measured, then Try It played with the sticks alone for twice Auto Off's time (runs, jumps,
#| a walk short of the d-pad's line, the right stick) and still on; let go, a stick resting inside its
#| dead middle, Auto Off powers it off at its time and not before, no POWER said; and the measure
#| itself, the sticks alone for longer than Auto Off's time, ending in Try It with no power-off

check-autooff-sticks: native
	@python3 tools/autooff-sticks-check.py
