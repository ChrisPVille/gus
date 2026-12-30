@ECHO OFF
REM GUS Write from two floppies: this one in A:, the one with the dictionary in B:.
REM Settings, copies and new documents go to B:, too.
SET GUSLIB=B:\
SET GUSHOME=B:\
B:
A:\GUS WRITE %1
A:
