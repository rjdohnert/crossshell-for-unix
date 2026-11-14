#include "install_manual.hpp"

#include <iostream>

void PrintInstallManual() {
    std::cout << R"(NAME
     install -- robust file and directory tree copy

SYNOPSIS
     install [options] <source> <destination> [pattern ...]

DESCRIPTION
     install copies selected files and directory trees with filtering, retries,
     optional mirroring, and worker threads. Source and destination trees must
     not be equal or nested within one another.

OPTIONS
     -s, --subdirs             Copy non-empty subdirectories.
     -e, --all-subdirs         Copy all subdirectories, including empty ones.
     -m, --mirror              Copy all subdirectories and purge destination extras.
     --purge                   Remove destination entries absent from the source.
     -l N, --level N           Limit traversal depth (0 means source root only).
     --move-files              Delete successfully copied source files.
     --move-all                Also remove empty source directories after copying.
     --create-zero             Create empty destination files; source files remain.
     --exclude-changed          Skip same-time files with different sizes.
     --exclude-newer            Skip files newer than destination copies.
     --exclude-older            Skip files older than destination copies.
     --exclude-files PATTERN    Exclude matching file names.
     --exclude-dirs PATTERN     Exclude matching directory names.
     --max-size N / --min-size N  Filter files by byte size.
     -r N, --retries N          Retry count (0..100; default 3).
     -w N, --wait N             Retry delay in seconds (0..3600; default 5).
     -j N, -t N, --threads N    Worker count (1..64; default 1).
     -n, -L, --dry-run          Report planned work without changing files.
     -v, --verbose              Include skipped and identical files.
     --no-file-list             Suppress individual file names.
     --no-dir-list              Suppress directory names.
     --no-header                Suppress the job header.
     --no-summary               Suppress the final summary.
     -h, --help                 Display this manual.
     -V, --version              Display version information.

EXIT STATUS
     0x01: files or directories copied; 0x02: extras detected;
     0x04: copy size mismatch; 0x08: copy or cleanup failure;
     0x10: invalid parameters or fatal source/destination error.

EXAMPLES
     install --mirror -j 8 C:\Workspace D:\Backups\Workspace
     install -e --exclude-files=*.obj --exclude-dirs=.git C:\Src C:\Dst
)";
}
