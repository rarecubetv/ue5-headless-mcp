#pragma once

#include "Commandlets/Commandlet.h"
#include "McpDaemonCommandlet.generated.h"

/**
 * Persistent headless MCP server daemon for AI-first Unreal Engine 5.9 workflows.
 *
 * Launch example:
 *   HeadlessAIEditor-Cmd HeadlessDemo.uproject -run=McpDaemon -nullrhi -unattended -nop4 -nosplash -nosound -ModelContextProtocolStartServer -Port=8000
 */
UCLASS()
class UNREALHEADLESSMCP_API UMcpDaemonCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UMcpDaemonCommandlet();

	virtual int32 Main(const FString& Params) override;
};
