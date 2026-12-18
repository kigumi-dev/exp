#include <tee_internal_api.h>
#include <tee_ta_api.h>
#include <stdint.h>

#include "user_ta_header_defines.h"

extern int kigumi_main(int argc, char **argv);
extern int64_t kg_add(int64_t a, int64_t b);

TEE_Result TA_CreateEntryPoint(void)
{
	if (kigumi_main(0, 0) != 0)
		return TEE_ERROR_GENERIC;
	return TEE_SUCCESS;
}

void TA_DestroyEntryPoint(void)
{
}

TEE_Result TA_OpenSessionEntryPoint(uint32_t param_types, TEE_Param params[4],
				    void **sess_ctx)
{
	(void)params;
	if (param_types != TEE_PARAM_TYPES(TEE_PARAM_TYPE_NONE, TEE_PARAM_TYPE_NONE,
					   TEE_PARAM_TYPE_NONE, TEE_PARAM_TYPE_NONE))
		return TEE_ERROR_BAD_PARAMETERS;
	*sess_ctx = 0;
	return TEE_SUCCESS;
}

void TA_CloseSessionEntryPoint(void *sess_ctx)
{
	(void)sess_ctx;
}

TEE_Result TA_InvokeCommandEntryPoint(void *sess_ctx, uint32_t cmd_id,
				      uint32_t param_types, TEE_Param params[4])
{
	int64_t result;

	(void)sess_ctx;
	if (cmd_id != 0 ||
	    param_types != TEE_PARAM_TYPES(TEE_PARAM_TYPE_VALUE_INPUT,
					   TEE_PARAM_TYPE_VALUE_INPUT,
					   TEE_PARAM_TYPE_VALUE_OUTPUT,
					   TEE_PARAM_TYPE_NONE))
		return TEE_ERROR_BAD_PARAMETERS;
	result = kg_add((int64_t)params[0].value.a, (int64_t)params[1].value.a);
	params[2].value.a = (uint32_t)result;
	return TEE_SUCCESS;
}
