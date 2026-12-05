/* macos_acl.c — Darwin extended-ACL operations anchored to an open fd. */
#include "foundation/macos_acl.h"

#include <stddef.h>

#ifdef __APPLE__

#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/acl.h>

bool cbm_macos_extended_acl_fd_is_empty(int fd) {
    if (fd < 0) {
        return false;
    }

    errno = 0;
    acl_t acl = acl_get_fd_np(fd, ACL_TYPE_EXTENDED);
    if (!acl) {
        /* Darwin reports an object with no extended ACL as ENOENT on some
         * filesystems.  All other retrieval failures are fail-closed. */
        return errno == ENOENT;
    }

    acl_entry_t entry = NULL;
    errno = 0;
    int entry_result = acl_get_entry(acl, ACL_FIRST_ENTRY, &entry);
    int entry_error = errno;
    int free_result = acl_free(acl);

    /* Darwin returns 0 for an entry and -1/EINVAL when an empty ACL (or the
     * end of an ACL) is reached.  Looking only at the first entry makes every
     * nonempty ACL unsafe, independent of its allow/deny permissions. */
    return entry_result == -1 && entry_error == EINVAL && free_result == 0;
}

static bool macos_acl_allow_entry_is_traverse_only(acl_entry_t entry) {
    acl_permset_mask_t perm_mask = 0;
    if (acl_get_permset_mask_np(entry, &perm_mask) != 0) {
        return false;
    }
    if ((perm_mask & ~(acl_permset_mask_t)ACL_SEARCH) != 0) {
        return false;
    }

    acl_flagset_t flags = NULL;
    if (acl_get_flagset_np(entry, &flags) != 0 || !flags) {
        return false;
    }
    static const acl_flag_t propagation_flags[] = {
        ACL_ENTRY_FILE_INHERIT,
        ACL_ENTRY_DIRECTORY_INHERIT,
        ACL_ENTRY_ONLY_INHERIT,
    };
    for (size_t index = 0; index < sizeof(propagation_flags) / sizeof(propagation_flags[0]);
         index++) {
        if (acl_get_flag_np(flags, propagation_flags[index]) != 0) {
            return false;
        }
    }
    return true;
}

bool cbm_macos_extended_acl_fd_is_deny_or_traverse_only(int fd) {
    struct stat status;
    if (fd < 0 || fstat(fd, &status) != 0 || !S_ISDIR(status.st_mode)) {
        return false;
    }

    errno = 0;
    acl_t acl = acl_get_fd_np(fd, ACL_TYPE_EXTENDED);
    if (!acl) {
        /* As with the empty predicate, ENOENT is Darwin's ACL-less result on
         * some filesystems. Retrieval errors other than ENOENT are unsafe. */
        return errno == ENOENT;
    }

    bool safe = true;
    acl_entry_t entry = NULL;
    int entry_id = ACL_FIRST_ENTRY;
    for (;;) {
        errno = 0;
        int entry_result = acl_get_entry(acl, entry_id, &entry);
        int entry_error = errno;
        if (entry_result == -1) {
            safe = entry_error == EINVAL;
            break;
        }
        if (entry_result != 0 || !entry) {
            safe = false;
            break;
        }
        acl_tag_t tag = (acl_tag_t)0;
        if (acl_get_tag_type(entry, &tag) != 0) {
            safe = false;
            break;
        }
        if (tag == ACL_EXTENDED_DENY) {
            /* Explicit DENY entries only restrict access. */
        } else if (tag == ACL_EXTENDED_ALLOW) {
            if (!macos_acl_allow_entry_is_traverse_only(entry)) {
                safe = false;
                break;
            }
        } else {
            safe = false;
            break;
        }
        entry_id = ACL_NEXT_ENTRY;
    }

    int free_result = acl_free(acl);
    return safe && free_result == 0;
}

bool cbm_macos_extended_acl_fd_clear(int fd) {
    if (fd < 0) {
        return false;
    }
    acl_t empty = acl_init(0);
    if (!empty) {
        return false;
    }
    bool cleared = acl_set_fd_np(fd, empty, ACL_TYPE_EXTENDED) == 0;
    bool freed = acl_free(empty) == 0;
    return cleared && freed && cbm_macos_extended_acl_fd_is_empty(fd);
}

#else

bool cbm_macos_extended_acl_fd_is_empty(int fd) {
    return fd >= 0;
}

bool cbm_macos_extended_acl_fd_is_deny_or_traverse_only(int fd) {
    return fd >= 0;
}

bool cbm_macos_extended_acl_fd_clear(int fd) {
    return fd >= 0;
}

#endif
