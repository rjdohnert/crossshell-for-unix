Name: fixture
Version: 1.2
Release: 3
Summary: End-to-end fixture package
License: MIT
BuildArch: noarch
Requires: runtime >= 2.4, legacy = 1, compat (>= 1.1)
Provides: fixture-api > 1
Conflicts: obsolete < 4

%description
Fixture used to validate package metadata and payload generation.

%files
usr/bin/fixture.txt
