#ifndef __CHILDREN_H__
#define __CHILDREN_H__

#ifndef _UNISTD_HEADERS_H
#include "unistd_headers.h"
#endif /* _UNISTD_HEADERS_H */

#include "clib4.h"

BOOL insertSpawnedChildren(uint32 pid, uint32 gid, const char *parentUuid, const char *fdInherit);
struct Clib4Children *findSpawnedChildrenByPid(uint32 pid);
struct Clib4Children *findSpawnedChildrenByGid(uint32 pid, uint32 gid);
void addSpawnedChildrenPipeHandle(uint32 pid, FILE *pipe);
pid_t findSpawnedChildrenPidByPipe(FILE *pipe);
void spawnedProcessExit(int32 rc, int32 data UNUSED);
void spawnedProcessEnter(int32 entry_data);
void import_inherited_fds_from_spec(struct _clib4 *__clib4, const char *spec);
void import_pending_fds_for_process(struct _clib4 *__clib4, uint32 pid, uint32 ppid);

struct spawnData {
	gid_t groupId;
	struct Task *parentTask;
	char parentUuid[UUID4_LEN + 1];
	char *fdInherit;
	/* TRUE when the structure was allocated with AllocVecTags by the
	 * spawning parent and must be released with FreeVec by the child in
	 * spawnedProcessEnter. FALSE when it lives on the parent's stack
	 * (spawnvpe_fork and popen, which wait until childReady is set), or the
	 * parent frees it (spawnv with P_WAIT, which waits for the child's end). */
	BOOL freeData;
	/* Only used when freeData is FALSE: spawnedProcessEnter stores the
	 * child's pid in childPid and then sets childReady, as its last access
	 * to the structure, before it signals SIGF_CHILD. */
	uint32 childPid;
	BOOL childReady;
};

#endif