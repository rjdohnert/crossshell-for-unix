[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = 'High')]
param(
    [switch]$Apply,
    [string]$BinDirectory
)

$ErrorActionPreference = 'Stop'

$utilityNames = @(
    'a2pdf.exe',
    'arch.exe',
    'auditctl.exe',
    'autotool.exe',
    'awk.exe',
    'base.exe',
    'basename.exe',
    'bat.exe',
    'bc.exe',
    'bdf.exe',
    'busybox.exe',
    'cal.exe',
    'cat.exe',
    'cbasic.exe',
    'cc.exe',
    'chattr.exe',
    'chcon.exe',
    'chgrp.exe',
    'chmod.exe',
    'chown.exe',
    'chroot.exe',
    'clock.exe',
    'cmake.exe',
    'cmp.exe',
    'comm.exe',
    'compress.exe',
    'conexec.exe',
    'cp.exe',
    'cpio.exe',
    'cron.exe',
    'crossforge.exe',
    'csplit.exe',
    'cut.exe',
    'dc.exe',
    'dd.exe',
    'detab.exe',
    'diff.exe',
    'diff3.exe',
    'dig.exe',
    'dircolors.exe',
    'dirname.exe',
    'dirtree.exe',
    'diskinfo.exe',
    'dladm.exe',
    'dmesg.exe',
    'dos2unix.exe',
    'driverctl.exe',
    'dskctl.exe',
    'du.exe',
    'entab.exe',
    'env.exe',
    'errpt.exe',
    'eve.exe',
    'exec.exe',
    'expire.exe',
    'expr.exe',
    'false.exe',
    'fd.exe',
    'fdisk.exe',
    'file.exe',
    'findmnt.exe',
    'fold.exe',
    'fsctl.exe',
    'fsctl2.exe',
    'getent.exe',
    'getfacl.exe',
    'grep.exe',
    'groupadd.exe',
    'groupdel.exe',
    'groupmod.exe',
    'groups.exe',
    'gsar.exe',
    'gzip.exe',
    'handles.exe',
    'head.exe',
    'host.exe',
    'hostid.exe',
    'hostmap.exe',
    'htop.exe',
    'iconv.exe',
    'id.exe',
    'inetd.exe',
    'install.exe',
    'ioscan.exe',
    'iostat.exe',
    'ipadm.exe',
    'join.exe',
    'jq.exe',
    'kgdb.exe',
    'kill.exe',
    'killall.exe',
    'last.exe',
    'less.exe',
    'lex.exe',
    'ln.exe',
    'locate.exe',
    'logger.exe',
    'logname.exe',
    'logout.exe',
    'ls.exe',
    'lsattr.exe',
    'lsbt.exe',
    'lscfg.exe',
    'lsdev.exe',
    'lspci.exe',
    'lssrc.exe',
    'lsusb.exe',
    'lsuser.exe',
    'lsvg.exe',
    'lswifi.exe',
    'ltrace.exe',
    'm4.exe',
    'machinfo.exe',
    'mailx.exe',
    'make.exe',
    'makedepend.exe',
    'man.exe',
    'md5sum.exe',
    'meminfo.exe',
    'mkboot.exe',
    'mkfifo.exe',
    'mkfs.exe',
    'mktemp.exe',
    'mount.exe',
    'mtr.exe',
    'mv.exe',
    'mvdir.exe',
    'nc.exe',
    'netconf.exe',
    'netctl.exe',
    'netmap.exe',
    'newshell.exe',
    'nfsctl.exe',
    'nice.exe',
    'ninja.exe',
    'nl.exe',
    'nodename.exe',
    'nohup.exe',
    'nproc.exe',
    'od.exe',
    'paste.exe',
    'patch.exe',
    'pax.exe',
    'pbcopy.exe',
    'pbpaste.exe',
    'pgrep.exe',
    'pinky.exe',
    'pkg.exe',
    'pkill.exe',
    'portmap.exe',
    'pr.exe',
    'printenv.exe',
    'printf.exe',
    'prtconf.exe',
    'ps.exe',
    'pskill.exe',
    'pstree.exe',
    'pthctl.exe',
    'ptime.exe',
    'purge.exe',
    'pv.exe',
    'pwd.exe',
    'rcp.exe',
    'read.exe',
    'realpath.exe',
    'reboot.exe',
    'recode.exe',
    'recycle.exe',
    'refresh.exe',
    'registryctl.exe',
    'rename.exe',
    'renice.exe',
    'resolve.exe',
    'rg.exe',
    'rm.exe',
    'rpm.exe',
    'rpmbuild.exe',
    'rsync.exe',
    'runcon.exe',
    'sar.exe',
    'script.exe',
    'search.exe',
    'sed.exe',
    'seq.exe',
    'sequence.exe',
    'setboot.exe',
    'setfacl.exe',
    'sha256sum.exe',
    'sleep.exe',
    'spawn.exe',
    'split.exe',
    'ss.exe',
    'startsrc.exe',
    'stat.exe',
    'stdbuf.exe',
    'stop.exe',
    'stopsrc.exe',
    'strace.exe',
    'strings.exe',
    'su.exe',
    'sudo.exe',
    'supervisord.exe',
    'suspend.exe',
    'swlist.exe',
    'sync.exe',
    'sysctl.exe',
    'tail.exe',
    'tee.exe',
    'test.exe',
    'threads.exe',
    'tmux.exe',
    'top.exe',
    'touch.exe',
    'tr.exe',
    'traceroute.exe',
    'true.exe',
    'truncate.exe',
    'ts.exe',
    'tsort.exe',
    'tty.exe',
    'typeset.exe',
    'ufw.exe',
    'ulimit.exe',
    'umask.exe',
    'uname.exe',
    'uncompress.exe',
    'uniq.exe',
    'unix2dos.exe',
    'unxz.exe',
    'unzip.exe',
    'uptime.exe',
    'useradd.exe',
    'userdel.exe',
    'usermod.exe',
    'vcc.exe',
    'vhdctl.exe',
    'vmstat.exe',
    'w.exe',
    'wall.exe',
    'watch.exe',
    'wc.exe',
    'wget.exe',
    'whence.exe',
    'whereami.exe',
    'whereis.exe',
    'which.exe',
    'who.exe',
    'whois.exe',
    'winobj.exe',
    'wipe.exe',
    'wslmgr.exe',
    'xargs.exe',
    'xls.exe',
    'xmic.exe',
    'xorriso.exe',
    'xsh.exe',
    'xz.exe',
    'yacc.exe',
    'yes.exe',
    'yum.exe',
    'zcat.exe',
    'zgrep.exe',
    'zip.exe',
    'zstd.exe'
)

if ([string]::IsNullOrWhiteSpace($BinDirectory)) {
    $sourceCandidates = @(
        (Join-Path $PSScriptRoot 'bin'),
        (Join-Path (Get-Location).Path 'bin')
    )
    $sourceDirectory = $sourceCandidates |
        Where-Object { Test-Path -LiteralPath $_ -PathType Container } |
        Select-Object -First 1
    if ([string]::IsNullOrWhiteSpace($sourceDirectory)) {
        throw "Reference binaries were not found beside the script or in the current directory. Specify -BinDirectory '<repository>\bin'."
    }
} else {
    $sourceDirectory = $BinDirectory
    if (-not (Test-Path -LiteralPath $sourceDirectory -PathType Container)) {
        throw "Specified reference binary directory is missing: $sourceDirectory"
    }
}
$sourceDirectory = (Resolve-Path -LiteralPath $sourceDirectory).Path
if ($utilityNames.Count -ne 264 -or
    (@($utilityNames | Sort-Object -Unique)).Count -ne $utilityNames.Count) {
    throw 'The explicit executable allowlist is incomplete or contains duplicates.'
}

$windowsDirectory = $env:windir
if ([string]::IsNullOrWhiteSpace($windowsDirectory)) {
    throw 'The Windows directory could not be determined.'
}
$systemDirectory = if ([Environment]::Is64BitOperatingSystem -and
                       -not [Environment]::Is64BitProcess) {
    Join-Path $windowsDirectory 'Sysnative'
} else {
    Join-Path $windowsDirectory 'System32'
}

Write-Host "Explicit CrossShell executable allowlist ($($utilityNames.Count) names):"
$utilityNames | ForEach-Object { Write-Host "  $_" }
Write-Host "Target directory: $systemDirectory"

$matches = [System.Collections.Generic.List[object]]::new()
foreach ($name in $utilityNames) {
    $targetPath = Join-Path $systemDirectory $name
    $sourcePath = Join-Path $sourceDirectory $name
    if (-not (Test-Path -LiteralPath $targetPath -PathType Leaf)) {
        Write-Host "SKIP $name -- not present in the target directory"
        continue
    }
    if (-not (Test-Path -LiteralPath $sourcePath -PathType Leaf)) {
        Write-Host "SKIP $name -- reference executable is missing"
        continue
    }

    $targetItem = Get-Item -LiteralPath $targetPath -Force
    if (($targetItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        Write-Host "SKIP $name -- target is a reparse point"
        continue
    }

    $signature = Get-AuthenticodeSignature -FilePath $targetPath
    if ($signature.Status -ne 'NotSigned') {
        Write-Host "SKIP $name -- target has signature status $($signature.Status)"
        continue
    }

    $targetHash = (Get-FileHash -LiteralPath $targetPath -Algorithm SHA256).Hash
    $sourceHash = (Get-FileHash -LiteralPath $sourcePath -Algorithm SHA256).Hash
    if ($targetHash -ine $sourceHash) {
        Write-Host "SKIP $name -- SHA-256 differs from the repository executable"
        continue
    }

    Write-Host "MATCH $name -- SHA-256 $targetHash"
    $matches.Add([pscustomobject]@{
        Name       = $name
        Path       = $targetPath
        SourcePath = $sourcePath
        Hash       = $targetHash
    })
}

if ($matches.Count -eq 0) {
    Write-Host 'No unsigned hash-identical CrossShell executables were found.'
    return
}

if (-not $Apply) {
    Write-Host "Dry run only: $($matches.Count) matching file(s) would be removed."
    Write-Host 'Review the matches, then rerun with -Apply to remove them.'
    return
}

if (-not $WhatIfPreference) {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    try {
        $principal = [Security.Principal.WindowsPrincipal]::new($identity)
        if (-not $principal.IsInRole(
                [Security.Principal.WindowsBuiltInRole]::Administrator)) {
            throw 'Open PowerShell as administrator before using -Apply.'
        }
    } finally {
        $identity.Dispose()
    }
}

if ($PSCmdlet.ShouldProcess(
        "$systemDirectory ($($matches.Count) verified files)",
        'Remove hash-verified CrossShell executables')) {
    foreach ($match in $matches) {
        $currentHash = (Get-FileHash -LiteralPath $match.Path -Algorithm SHA256).Hash
        $currentSourceHash = (Get-FileHash -LiteralPath $match.SourcePath -Algorithm SHA256).Hash
        if ($currentHash -ine $match.Hash -or $currentSourceHash -ine $match.Hash) {
            Write-Warning "Skipped $($match.Name): file changed after verification."
            continue
        }
        Remove-Item -LiteralPath $match.Path -Force
        Write-Host "REMOVED $($match.Name)"
    }
}
