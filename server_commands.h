#ifndef SERVER_COMMANDS_H
#define SERVER_COMMANDS_H 1

enum cmds_enums parse_cmds(char *cmd);
enum cmds_enums_server parse_cmds_server(char *cmd);

enum cmds_enums {
	CMD_LIST,
	CMD_ORCA,
	CMD_NONE
};

enum cmds_enums_server {
	SCMD_QUIT,
	SCMD_NONE
};

#endif
