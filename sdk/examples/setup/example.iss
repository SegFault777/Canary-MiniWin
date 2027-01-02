; A package of the shared-library demo. First build its two files and the setup program:
;   tools/build_mwp.sh sdk/examples/slbdemo.c && tools/build_slb.sh sdk/examples/slb/mathlib.c && tools/build_mwp.sh sdk/installer/setup.c
;   python3 tools/mwsetup.py sdk/examples/setup/example.iss
[Setup]
AppName=Library Demo
AppVersion=1.0
AppPublisher=SegFault777
DefaultDirName=libdemo
OutputBaseFilename=libdemo-setup
OutputFormat=both
LicenseFile=license.txt

[Files]
Source: "../../../build/slbdemo.mwp"; DestDir: "{app}"; DestName: "LIBDEMO.mwp"
Source: "../../../build/mathlib.slb"; DestDir: "{app}\lib"

[Icons]
Name: "{userdesktop}\Library Demo"; Filename: "{app}\LIBDEMO.mwp"
