Name: fixture
Version: 1.2
Release: 3
Summary: Check mode fixture
License: MIT

%description
Checks that -bl validates files without executing build stages.

%prep
echo stage-ran > "%BUILDROOT%\prep-ran.txt"

%files
usr/bin/fixture.txt
