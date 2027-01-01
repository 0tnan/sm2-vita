// The threads library looks every 500 us, in each thread that waits for a condition, whether somebody has cancelled
// it: two system calls and two changes of thread, 2000 times per second and per sleeping thread, on cores that
// others need. Nothing here cancels threads: one wait, until the wake up. (Linked with --wrap, see vpk.sh)
#ifdef __vita__
int g_hostPolls = 0; // 1: as the library does (option reveils=1)

extern "C" int pte_osSemaphorePend(int semaphore, unsigned int* timeoutMs);
extern "C" int __real_pte_osSemaphoreCancellablePend(int semaphore, unsigned int* timeoutMs);
extern "C" int __wrap_pte_osSemaphoreCancellablePend(int semaphore, unsigned int* timeoutMs)
{
	// too long for the system's microseconds, on 32 bits: the library's way
	if(g_hostPolls || (timeoutMs && *timeoutMs > 4000000)) return __real_pte_osSemaphoreCancellablePend(semaphore, timeoutMs);
	return pte_osSemaphorePend(semaphore, timeoutMs);
}
#endif
