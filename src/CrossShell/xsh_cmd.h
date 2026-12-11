#ifndef XSH_CMD_H
#define XSH_CMD_H

#include "xsh_types.h"

int CmdAssoc(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdAttrib(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdBreak(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdCall(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdCd(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdChoice(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdCls(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdColor(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdComp(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdCopy(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdDate(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdDelete(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdDir(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdDoskey(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdEcho(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdEndlocal(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdExit(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdFc(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdFind(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdFindstr(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdFor(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdFtype(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdGoto(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdHelp(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdIf(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdLabel(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdMkdir(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdMklink(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdMore(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdMove(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdPath(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdPause(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdPopd(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdPrompt(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdPushd(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdReg(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdRem(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdRename(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdRmdir(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdRobocopy(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdSet(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdSetlocal(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdShift(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdSort(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdStart(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdSubst(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdTaskkill(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdTasklist(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdTime(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdTitle(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdTree(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdType(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdVer(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdVerify(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdVol(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdWhere(ShellContext *ctx, int argc, char **argv, const char *raw);
int CmdXcopy(ShellContext *ctx, int argc, char **argv, const char *raw);

#endif
