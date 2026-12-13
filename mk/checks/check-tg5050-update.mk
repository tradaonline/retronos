CHECKS += check-tg5050-update
#| MENU > System Update's client on the TG5050 (tools/tg5050-update.c, installed as zyperos-update),
#| built for this computer against a local server standing in for the GitHub release: the same
#| version is up to date, a wrong SHA-256 stages nothing, a cut download resumes, a boot image is
#| never staged before its system, a stalled link ends as stopped, Cancel stops the download at
#| work and removes what it left. Needs libcurl and OpenSSL's headers.

check-tg5050-update:
	@python3 tools/tg5050-safety-check.py fan
	@python3 tools/tg5050-safety-check.py ota
	@sh tools/tg5050-update-check.sh
