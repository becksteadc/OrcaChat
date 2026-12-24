#include <string.h>
#include "server_commands.h"

enum cmds_enums_server parse_cmds_server(char *cmd){
	if(strncmp(cmd, "--quit", strlen("--quit")) == 0){
		return SCMD_QUIT;
	}
    return SCMD_NONE;

}

enum cmds_enums parse_cmds(char *cmd){
	if(strncmp(cmd, "--list", strlen("--list")) == 0){
		return CMD_LIST;
	}
	if(strncmp(cmd, "--orca", strlen("--orca")) == 0){
		return CMD_ORCA;
	}
	return CMD_NONE;
}
