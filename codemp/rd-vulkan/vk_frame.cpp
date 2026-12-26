/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "tr_local.h"
#include "vk_memory_requirements.h"

void vk_create_sync_primitives( void )
{
    uint32_t i;
    VkFenceCreateInfo fence_desc;
    VkSemaphoreCreateInfo desc;

    desc.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;

#ifdef USE_UPLOAD_QUEUE
	VK_REQUIRE_SUCCESS( qvkCreateSemaphore( vk.device, &desc, NULL, &vk.image_uploaded2 ) );
#endif

	// all commands submitted
    for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ )
    {
        desc.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        desc.pNext = NULL;
        desc.flags = 0;

        // swapchain image acquired
        VK_REQUIRE_SUCCESS( qvkCreateSemaphore( vk.device, &desc, NULL, &vk.tess[i].image_acquired ) );
#ifdef USE_UPLOAD_QUEUE
		// second semaphore to synchronize additional tasks (e.g. image upload)
		VK_REQUIRE_SUCCESS( qvkCreateSemaphore( vk.device, &desc, NULL, &vk.tess[i].rendering_finished2 ) );
#endif
#ifdef USE_RTX
        VK_CHECK( qvkCreateSemaphore( vk.device, &desc, NULL, &vk.tess[i].semaphores.trace_finished ) );
        VK_CHECK( qvkCreateSemaphore( vk.device, &desc, NULL, &vk.tess[i].semaphores.transfer_finished ) );


	    vk.tess[i].semaphores.trace_signaled = false;
	    vk.tess[i].semaphores.prev_trace_signaled = false;
#endif

        fence_desc.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence_desc.pNext = NULL;
		//fence_desc.flags = VK_FENCE_CREATE_SIGNALED_BIT; // so it can be used to start rendering
		fence_desc.flags = 0; // non-signalled state
        VK_REQUIRE_SUCCESS( qvkCreateFence( vk.device, &fence_desc, NULL, &vk.tess[i].rendering_finished_fence ) );

        vk_debug("Created sync primitives \n");
		//vk.tess[i].waitForFence = qtrue;
        vk.tess[i].waitForFence = qfalse;

        VK_SET_OBJECT_NAME( vk.tess[i].image_acquired, va("image_acquired semaphore %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_SEMAPHORE_EXT );
#ifdef USE_UPLOAD_QUEUE
		VK_SET_OBJECT_NAME( vk.tess[i].rendering_finished2, va( "rendering_finished2 semaphore %i", i ), VK_DEBUG_REPORT_OBJECT_TYPE_SEMAPHORE_EXT );
#endif
        VK_SET_OBJECT_NAME( vk.tess[i].rendering_finished_fence, "rendering_finished fence", VK_DEBUG_REPORT_OBJECT_TYPE_FENCE_EXT );
#ifdef USE_RTX       
        VK_SET_OBJECT_NAME( vk.tess[i].semaphores.trace_finished, "trace_finished fence", VK_DEBUG_REPORT_OBJECT_TYPE_FENCE_EXT );
        VK_SET_OBJECT_NAME( vk.tess[i].semaphores.transfer_finished, "transfer_finished fence", VK_DEBUG_REPORT_OBJECT_TYPE_FENCE_EXT );
#endif
    }

	fence_desc.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	fence_desc.pNext = NULL;
	fence_desc.flags = 0;

#ifdef USE_UPLOAD_QUEUE
	VK_REQUIRE_SUCCESS( qvkCreateFence( vk.device, &fence_desc, NULL, &vk.aux_fence ) );
	VK_SET_OBJECT_NAME( vk.aux_fence, "aux fence", VK_DEBUG_REPORT_OBJECT_TYPE_FENCE_EXT );

	vk.rendering_finished = VK_NULL_HANDLE;
	vk.image_uploaded = VK_NULL_HANDLE;
	vk.aux_fence_wait = qfalse;
#endif
}

void vk_destroy_sync_primitives( void )
{
    uint32_t i;

    vk_debug("Destroy Sempahore and Fence\n");

#ifdef USE_UPLOAD_QUEUE
	qvkDestroySemaphore( vk.device, vk.image_uploaded2, NULL );
#endif

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
        qvkDestroySemaphore(vk.device, vk.tess[i].image_acquired, NULL);
#ifdef USE_UPLOAD_QUEUE
		qvkDestroySemaphore( vk.device, vk.tess[i].rendering_finished2, NULL );
#endif
#ifdef USE_RTX
        qvkDestroySemaphore(vk.device, vk.tess[i].semaphores.trace_finished, NULL);
        qvkDestroySemaphore(vk.device, vk.tess[i].semaphores.transfer_finished, NULL);
#endif

        qvkDestroyFence(vk.device, vk.tess[i].rendering_finished_fence, NULL);
        vk.tess[i].waitForFence = qfalse;
        vk.tess[i].swapchain_image_acquired = qfalse;
    }

#ifdef USE_UPLOAD_QUEUE
	qvkDestroyFence( vk.device, vk.aux_fence, NULL );

	vk.rendering_finished = VK_NULL_HANDLE;
	vk.image_uploaded = VK_NULL_HANDLE;
#endif
}

void vk_create_framebuffers()
{
    vk_debug("Create vk.framebuffers \n");

    VkImageView attachments[3];
    VkFramebufferCreateInfo desc;
    uint32_t i;

    desc.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;
    desc.pAttachments = attachments;
    desc.layers = 1;

    for (i = 0; i < vk.swapchain_image_count; i++)
    {
        desc.renderPass = vk.render_pass.main.handle;
        desc.attachmentCount = 2;
   
        if (i == 0) {
            desc.width = glConfig.vidWidth;
            desc.height = glConfig.vidHeight;
            attachments[0] = vk.color_image_view;
            attachments[1] = vk.depth.image_view;

            if (vk.msaaActive) {
                desc.attachmentCount = 3;
                attachments[2] = vk.msaa_image_view;
            }

            VK_REQUIRE_SUCCESS(qvkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.main[i]));
            VK_SET_OBJECT_NAME(vk.framebuffers.main[i], "framebuffer - main", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
        }
        else {
            vk.framebuffers.main[i] = vk.framebuffers.main[0];
        }

        // inspector / present
        desc.renderPass = vk.render_pass.inspector.handle;
        desc.attachmentCount = 1;
        desc.width = gls.windowWidth;
        desc.height = gls.windowHeight;
        attachments[0] = vk.swapchain_image_views[i];
  
        VK_REQUIRE_SUCCESS(qvkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.inspector[i]));
        VK_SET_OBJECT_NAME(vk.framebuffers.inspector[i], "framebuffer - inspector", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT); 
    }

    // gamma correction
    desc.renderPass = vk.render_pass.gamma.handle;
    desc.attachmentCount = 1;
    desc.width = glConfig.vidWidth;
    desc.height = glConfig.vidHeight;
    attachments[0] = vk.gamma_image_view;
    VK_CHECK(qvkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.gamma));
    VK_SET_OBJECT_NAME(vk.framebuffers.gamma, "framebuffer - gamma-correction", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);

#ifdef USE_RTX
    // rtx final blit lancoz
    desc.renderPass = vk.render_pass.rtx_final_blit.blit.handle;
    desc.attachmentCount = 1;
    desc.width = glConfig.vidWidth;
    desc.height = glConfig.vidHeight;

    attachments[0] = vk.color_image_view;

    VK_CHECK(qvkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.rtx_final_blit));
    VK_SET_OBJECT_NAME(vk.framebuffers.rtx_final_blit, "framebuffer - final blit lancoz", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
#endif

    // screenmap
    desc.renderPass = vk.render_pass.screenmap.handle;
    desc.attachmentCount = 2;
    desc.width = vk.screenMapWidth;
    desc.height = vk.screenMapHeight;

    // set color and depth attachment
    attachments[0] = vk.screenMap.color_image_view;
    attachments[1] = vk.screenMap.depth_image_view;

    if ((VkSampleCountFlagBits)vk.screenMapSamples > VK_SAMPLE_COUNT_1_BIT)
    {
        desc.attachmentCount = 3;
        attachments[2] = vk.screenMap.color_image_view_msaa;
    }

    VK_REQUIRE_SUCCESS(qvkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.screenmap));
    VK_SET_OBJECT_NAME(vk.framebuffers.screenmap, "framebuffer - screenmap", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);

#ifdef USE_VK_PBR
    // depth extract
    if ( vk.depth.extract.enabled )
    {
		// depth extract
		desc.renderPass = vk.depth.extract.render_pass.handle;
		desc.attachmentCount = 1;
		desc.width = glConfig.vidWidth;
		desc.height = glConfig.vidHeight;
		attachments[0] = vk.depth.extract.image_view;

	    VK_CHECK( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.depth.extract.framebuffer ) );
	    VK_SET_OBJECT_NAME( vk.depth.extract.framebuffer, "framebuffer - depth extract", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
    }
#endif

#ifdef VK_CUBEMAP
    if ( vk.cubemapActive )
    {
        // cubemap
        desc.renderPass = vk.render_pass.cubemap.handle;
        desc.attachmentCount = 2;
        desc.width = REF_CUBEMAP_SIZE;
        desc.height = REF_CUBEMAP_SIZE;
        
        attachments[1] = vk.cubeMap.depth_image_view;

        for ( int j = 0; j < 6; j++  ) 
        {
            attachments[0] = vk.cubeMap.color_image_view[j+1];

            VK_CHECK( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.cubemap[j] ) );
            VK_SET_OBJECT_NAME( vk.framebuffers.cubemap[j], va( "framebuffer - cubemap face %d", j ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
        } 
    }
#endif


    if ( vk.capture.image != VK_NULL_HANDLE )
    {
        attachments[0] = vk.capture.image_view;

        desc.renderPass = vk.render_pass.capture.handle;
        desc.pAttachments = attachments;
        desc.attachmentCount = 1;
        desc.width = gls.captureWidth;
        desc.height = gls.captureHeight;

        VK_REQUIRE_SUCCESS(qvkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.capture));
        VK_SET_OBJECT_NAME(vk.framebuffers.capture, "framebuffer - capture", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
    }

    if( vk.dglowActive )
    {
        uint32_t width = gls.captureWidth;
        uint32_t height = gls.captureHeight;

        desc.renderPass = vk.render_pass.dglow.extract.handle;
        desc.width = width;
        desc.height = height;

        desc.attachmentCount = 2;
        attachments[0] = vk.dglow_image_view[0];
        attachments[1] = vk.depth.image_view;

        if ( vk.msaaActive ) {
            desc.attachmentCount = 3;
            attachments[2] = vk.dglow_msaa_image_view;
        }

        VK_REQUIRE_SUCCESS( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.dglow.extract ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.dglow.extract, "framebuffer - dglow extract", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );

        for ( i = 0; i < ARRAY_LEN( vk.framebuffers.dglow.blur ); i += 2 )
        {
            width /= 2;
            height /= 2;

            desc.renderPass = vk.render_pass.dglow.blur[i].handle;
            desc.width = width;
            desc.height = height;
            desc.attachmentCount = 1;

            attachments[0] = vk.dglow_image_view[i + 0 + 1];
            VK_REQUIRE_SUCCESS( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.dglow.blur[i + 0] ) );

            attachments[0] = vk.dglow_image_view[i + 1 + 1];
            VK_REQUIRE_SUCCESS( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.dglow.blur[i + 1] ) );

            VK_SET_OBJECT_NAME( vk.framebuffers.dglow.blur[i + 0], va( "framebuffer - dglow blur %i", i + 0 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
            VK_SET_OBJECT_NAME( vk.framebuffers.dglow.blur[i + 1], va( "framebuffer - dglow blur %i", i + 1 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
        }
    }

    if ( vk.bloomActive )
    {
        uint32_t width = gls.captureWidth;
        uint32_t height = gls.captureHeight;

        // bloom color extraction
        desc.renderPass = vk.render_pass.bloom.extract.handle;
        desc.width = width;
        desc.height = height;

        desc.attachmentCount = 1;
        attachments[0] = vk.bloom_image_view[0];

        VK_REQUIRE_SUCCESS( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.bloom.extract ) );

        VK_SET_OBJECT_NAME( vk.framebuffers.bloom.extract, "framebuffer - bloom extraction", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );

        for ( i = 0; i < ARRAY_LEN(vk.framebuffers.bloom.blur); i += 2 )
        {
            width /= 2;
            height /= 2;

            desc.renderPass = vk.render_pass.bloom.blur[i].handle;
            desc.width = width;
            desc.height = height;
            desc.attachmentCount = 1;

            attachments[0] = vk.bloom_image_view[i + 0 + 1];
            VK_REQUIRE_SUCCESS( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.bloom.blur[i + 0] ) );

            attachments[0] = vk.bloom_image_view[i + 1 + 1];
            VK_REQUIRE_SUCCESS( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.bloom.blur[i + 1] ) );

            VK_SET_OBJECT_NAME( vk.framebuffers.bloom.blur[i + 0], va( "framebuffer - bloom blur %i", i + 0 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
            VK_SET_OBJECT_NAME( vk.framebuffers.bloom.blur[i + 1], va( "framebuffer - bloom blur %i", i + 1 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
        }
    }

#ifdef VK_PBR_BRDFLUT
    if ( vk.cubemapActive )
    {
        desc.renderPass = vk.render_pass.brdflut.handle;
        desc.width = desc.height = 512;  
        desc.attachmentCount = 1;

        attachments[0] = vk.brdflut_image_view;

        VK_CHECK( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.brdflut ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.brdflut, va( "framebuffer - brdf LUT" ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
    }
#endif

#ifdef USE_VK_SSAO
    // SSAO
    if ( vk.ssaoActive ) 
    {
        // extract
		desc.renderPass = vk.render_pass.ssao.extract.handle;
		desc.attachmentCount = 1;
        desc.width = gls.captureWidth;
        desc.height = gls.captureHeight;   
		attachments[0] = vk.ssao.extract.image_view;
		VK_CHECK( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.ssao.extract ) );
		VK_SET_OBJECT_NAME( vk.framebuffers.ssao.extract, "framebuffer - ssao", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );

        // blur
		desc.renderPass = vk.render_pass.ssao.blur.handle;
		attachments[0] = vk.ssao.blur.image_view;
		VK_CHECK( qvkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.ssao.blur ) );
		VK_SET_OBJECT_NAME( vk.framebuffers.ssao.blur, "framebuffer - ssao blur", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
    }
#endif
}

static void vk_destroy_framebuffer( VkFramebuffer *framebuffer )
{
    if ( framebuffer && *framebuffer != VK_NULL_HANDLE ) {
        qvkDestroyFramebuffer( vk.device, *framebuffer, NULL );
        *framebuffer = VK_NULL_HANDLE;
    }
}

void vk_destroy_framebuffers( void )
{
    uint32_t i;

    vk_debug("Destroy vk.framebuffers\n");

    for ( i = 0; i < vk.swapchain_image_count; i++ ) {
        if ( vk.framebuffers.main[i] != VK_NULL_HANDLE ) {
            if ( !vk.fboActive || i == 0 )
                vk_destroy_framebuffer( &vk.framebuffers.main[i] );
            else
                vk.framebuffers.main[i] = VK_NULL_HANDLE;
        }

        vk_destroy_framebuffer( &vk.framebuffers.inspector[i] );
    }

    vk_destroy_framebuffer( &vk.framebuffers.gamma );
    vk_destroy_framebuffer( &vk.framebuffers.screenmap );
    vk_destroy_framebuffer( &vk.framebuffers.capture );
    vk_destroy_framebuffer( &vk.framebuffers.bloom.extract );
    vk_destroy_framebuffer( &vk.framebuffers.dglow.extract );

    for ( i = 0; i < ARRAY_LEN( vk.framebuffers.bloom.blur ); i++ )
        vk_destroy_framebuffer( &vk.framebuffers.bloom.blur[i] );

    for ( i = 0; i < ARRAY_LEN( vk.framebuffers.dglow.blur ); i++ )
        vk_destroy_framebuffer( &vk.framebuffers.dglow.blur[i] );

#ifdef USE_VK_PBR
    vk_destroy_framebuffer( &vk.depth.extract.framebuffer );

#ifdef VK_PBR_BRDFLUT
    vk_destroy_framebuffer( &vk.framebuffers.brdflut );
#endif

#ifdef VK_CUBEMAP
    for ( i = 0; i < ARRAY_LEN( vk.framebuffers.cubemap ); i++ )
        vk_destroy_framebuffer( &vk.framebuffers.cubemap[i] );
#endif

#ifdef USE_VK_SSAO
    if ( vk.ssaoActive ) {
        vk_destroy_framebuffer( &vk.framebuffers.ssao.extract );
        vk_destroy_framebuffer( &vk.framebuffers.ssao.blur );
    }
#endif
#endif
}

static qboolean vk_find_screenmap_drawsurfs( void )
{
    const void* curCmd = &backEndData->commands.cmds;
    const drawBufferCommand_t* db_cmd;
    const drawSurfsCommand_t* ds_cmd;

    for (;; ) {
        curCmd = PADP(curCmd, sizeof(void*));
        switch (*(const int*)curCmd) {
        case RC_DRAW_BUFFER:
            db_cmd = (const drawBufferCommand_t*)curCmd;
            curCmd = (const void*)(db_cmd + 1);
            break;
        case RC_DRAW_SURFS:
            ds_cmd = (const drawSurfsCommand_t*)curCmd;
            return ds_cmd->refdef.needScreenMap;
        default:
            return qfalse;
        }
    }
}

#ifdef VK_PBR_BRDFLUT
void vk_create_brfdlut( void )
{
    if ( !vk.cubemapActive ) 
    {
        vk.brdflut_image_descriptor = tr.whiteImage->descriptor_set;
        return;
    }

    VkRenderPassBeginInfo   begin_info;
    VkClearValue            clear_values[1];
    VkCommandBuffer         command_buffer;
    VkViewport              viewport{};
    VkRect2D                scissor_rect{};
    uint32_t                size;

    command_buffer = vk_begin_command_buffer();
    size = 512;
    
    begin_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin_info.pNext = NULL;
    begin_info.renderPass = vk.render_pass.brdflut.handle;
    begin_info.framebuffer = vk.framebuffers.brdflut;
    begin_info.renderArea.offset.x = 0;
    begin_info.renderArea.offset.y = 0;
    begin_info.renderArea.extent.width = size;
    begin_info.renderArea.extent.height = size;

    Com_Memset( clear_values, 0, sizeof( clear_values ) );
    clear_values[0].color.float32[3] = 1.0f;

    begin_info.clearValueCount = 1;
    begin_info.pClearValues = clear_values;
	
    Com_Memset( &viewport, 0, sizeof( viewport ) );
    viewport.width = viewport.height = (float)size;
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    Com_Memset( &scissor_rect, 0, sizeof( scissor_rect ) );
    scissor_rect.extent.width = scissor_rect.extent.height = size;

    qvkCmdBeginRenderPass( command_buffer, &begin_info, VK_SUBPASS_CONTENTS_INLINE );
    qvkCmdSetScissor( command_buffer, 0, 1, &scissor_rect );
    qvkCmdSetViewport( command_buffer, 0, 1, &viewport ); 
    qvkCmdBindPipeline( command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.brdflut_pipeline );
    qvkCmdBindDescriptorSets( command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_brdflut, 0, 1, &vk.brdflut_image_descriptor, 0, NULL );
    qvkCmdDraw( command_buffer, 4, 1, 0, 0 );	
    qvkCmdEndRenderPass( command_buffer );

    vk_end_command_buffer( command_buffer, __func__ );
}
#endif

static void vk_frame_check_result(VkResult result, const char *operation)
{
	if (result != VK_SUCCESS)
		ri.Error(ERR_FATAL, "Vulkan: %s returned %s", operation, vk_result_string(result));
}

qboolean vk_begin_frame( void )
{
	VkCommandBufferBeginInfo begin_info;
	VkResult res;

	if ( vk.frame_count++ ) // might happen during stereo rendering
		return qtrue;

#ifdef USE_UPLOAD_QUEUE
	vk_flush_staging_buffer( qtrue );
#endif
#ifdef VK_COMPUTE_NORMALMAP
	vk_dispatch_compute_normalmaps();
#endif
	vk.cmd = &vk.tess[ vk.cmd_index ];

#ifdef USE_VK_IMGUI
    vk_imgui_profiler_begin_frame();
#endif

	if ( vk.cmd->waitForFence ) {
        size_t wait_for_fence_task = vk_imgui_profiler_start_task( "WaitForFence", RGBA_LE(0x2980b9ffu) );

#ifdef USE_RTX
        vk.current_frame_index =  vk.frame_counter % NUM_COMMAND_BUFFERS;
#endif
		res = qvkWaitForFences( vk.device, 1, &vk.cmd->rendering_finished_fence, VK_FALSE, 1e10 );
		// A timeout or lost device does not release the pending command buffer.
		vk_frame_check_result(res, "vkWaitForFences");

        vk_imgui_profiler_end_task( wait_for_fence_task );

		vk_frame_check_result(qvkResetFences(vk.device, 1, &vk.cmd->rendering_finished_fence), "vkResetFences");
		vk.cmd->waitForFence = qfalse;
    }

#ifdef USE_VK_IMGUI
    vk_reset_readback_cmd( vk.cmd_index );
#endif

	if ( !ri.VK_IsMinimized() && !vk.cmd->swapchain_image_acquired && backEnd.viewParms.targetCube == NULL ) {
		qboolean retry = qfalse;
_retry:
        size_t acquire_task = vk_imgui_profiler_start_task( "ImageAcquire",	RGBA_LE(0xd35400ffu) );
		res = qvkAcquireNextImageKHR( vk.device, vk.swapchain, 1 * 1000000000ULL, vk.cmd->image_acquired, VK_NULL_HANDLE, &vk.cmd->swapchain_image_index );
        vk_imgui_profiler_end_task( acquire_task );
		// when running via RDP: "Application has already acquired the maximum number of images (0x2)"
		// probably caused by "device lost" errors
		if ( res == VK_ERROR_OUT_OF_DATE_KHR && ri.VK_IsMinimized() ) {
			// Recreate after restore, when the surface has a usable extent again.
		} else if ( res != VK_SUCCESS && res != VK_SUBOPTIMAL_KHR ) {
			if ( res == VK_ERROR_OUT_OF_DATE_KHR && retry == qfalse ) {
				// swapchain re-creation needed
				retry = qtrue;
				vk_restart_swapchain( __func__ );
				goto _retry;
			} else if ( res != VK_TIMEOUT && res != VK_NOT_READY ) {
				ri.Error( ERR_FATAL, "vkAcquireNextImageKHR returned %s", vk_result_string( res ) );
			}
		} else {
			vk.cmd->swapchain_image_acquired = qtrue;
		}
	}

	if ( !vk.cmd->swapchain_image_acquired ) {
		// FBO rendering still supports background capture. Direct rendering
		// cannot record a render pass against an unacquired swapchain image.
		vk.cmd->swapchain_image_index = 0;
		if ( !vk.fboActive ) {
			vk.frame_count = 0;
			return qfalse;
		}
	}
    

    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.pNext = VK_NULL_HANDLE;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    begin_info.pInheritanceInfo = VK_NULL_HANDLE;

    vk_frame_check_result(qvkBeginCommandBuffer(vk.cmd->command_buffer, &begin_info), "vkBeginCommandBuffer");

	if ( vk.cmd->swapchain_image_acquired && vk.swapchain_images_inited[ vk.cmd->swapchain_image_index ] == qfalse ) {
		// perform initial swapchain image layout transition
		vk_record_image_layout_transition( vk.cmd->command_buffer, vk.swapchain_images[ vk.cmd->swapchain_image_index ],
			VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, vk.initSwapchainLayout,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0 );
	}

	// Ensure visibility of geometry buffers writes.
	//record_buffer_memory_barrier( vk.cmd->command_buffer, vk.cmd->vertex_buffer, vk.geometry_buffer_size, VK_PIPELINE_STAGE_HOST_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, VK_ACCESS_HOST_WRITE_BIT, VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT );

#if 0
	// add explicit layout transition dependency
	if ( vk.fboActive ) {
		record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );
	} else {
		record_image_layout_transition( vk.cmd->command_buffer, vk.swapchain_images[ vk.swapchain_image_index ], VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, 0 );
	}
#endif

#ifdef USE_VK_STATS
    if (vk.cmd->vertex_buffer_offset > vk.stats.vertex_buffer_max) {
        vk.stats.vertex_buffer_max = vk.cmd->vertex_buffer_offset;
    }

    if (vk.stats.push_size > vk.stats.push_size_max) {
        vk.stats.push_size_max = vk.stats.push_size;
    }
#endif

    vk.cmd->last_pipeline = VK_NULL_HANDLE;

    backEnd.screenMapDone = qfalse;
#ifdef USE_RTX
    VK_BeginRenderClear();
#endif
    if (vk_find_screenmap_drawsurfs()) {
        vk_begin_screenmap_render_pass();
    }
    else {
        vk_begin_main_render_pass();
    }

	// dynamic vertex buffer layout
    vk.cmd->vertex_buffer_offset = 0;
    vk.cmd->indirect_buffer_offset = 0;
    Com_Memset( vk.cmd->buf_offset, 0, sizeof( vk.cmd->buf_offset ) );
    Com_Memset( vk.cmd->vbo_offset, 0, sizeof( vk.cmd->vbo_offset ) );
    vk.cmd->curr_index_buffer = VK_NULL_HANDLE;
    vk.cmd->curr_index_offset = 0;
    vk.cmd->num_indexes = 0;

    Com_Memset(&vk.cmd->descriptor_set, 0, sizeof(vk.cmd->descriptor_set));
    vk.cmd->descriptor_set.start = ~0U;
    //vk.cmd->descriptor_set.end = 0;

    Com_Memset(&vk.cmd->scissor_rect, 0, sizeof(vk.cmd->scissor_rect));

#ifdef USE_VK_STATS
    // other stats
    vk.stats.push_size = 0;
#endif
	return qtrue;
}

void vk_release_indirect_buffers( void )
{
    uint32_t i;

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
        VK_DESTROY_BUFFER(vk.device, vk.tess[i].indirect_buffer);
        vk.tess[i].indirect_buffer = VK_NULL_HANDLE;
        if (vk.tess[i].indirect_buffer_memory != VK_NULL_HANDLE) {
            VK_FREE_MEMORY(vk.device, vk.tess[i].indirect_buffer_memory);
            vk.tess[i].indirect_buffer_memory = VK_NULL_HANDLE;
        }
    }

    VK_FREE_MEMORY(vk.device, vk.indirect_buffer_memory);
    vk.indirect_buffer_memory = VK_NULL_HANDLE;
}

void vk_release_geometry_buffers( void )
{
    uint32_t i;

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
        VK_DESTROY_BUFFER(vk.device, vk.tess[i].vertex_buffer);
        vk.tess[i].vertex_buffer = VK_NULL_HANDLE;
        if (vk.tess[i].vertex_buffer_memory != VK_NULL_HANDLE) {
            VK_FREE_MEMORY(vk.device, vk.tess[i].vertex_buffer_memory);
            vk.tess[i].vertex_buffer_memory = VK_NULL_HANDLE;
        }
    }

    VK_FREE_MEMORY(vk.device, vk.geometry_buffer_memory);
    vk.geometry_buffer_memory = VK_NULL_HANDLE;
}

static void vk_resize_geometry_buffer( void )
{
    uint32_t i;

    vk_end_render_pass();

    vk_frame_check_result(qvkEndCommandBuffer(vk.cmd->command_buffer), "vkEndCommandBuffer");

    //VK_CHECK(qvkResetCommandBuffer(vk.cmd->command_buffer, (VkCommandBufferResetFlagBits)1));
    //VK_CHECK(qvkResetCommandBuffer(vk.cmd->command_buffer, 0);

    vk_wait_idle();

	vk.renderPassIndex = RENDER_PASS_MAIN;
#ifdef USE_UPLOAD_QUEUE
	vk_wait_staging_buffer();
	if ( vk.image_uploaded != VK_NULL_HANDLE ) {
		VkSemaphoreCreateInfo desc;
		qvkDestroySemaphore( vk.device, vk.image_uploaded2, NULL );
		desc.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		desc.pNext = NULL;
		desc.flags = 0;
		VK_CHECK( qvkCreateSemaphore( vk.device, &desc, NULL, &vk.image_uploaded2 ) );
		vk.image_uploaded = VK_NULL_HANDLE;
	}
	vk.rendering_finished = VK_NULL_HANDLE;
#endif

    vk_release_geometry_buffers();

    vk_create_vertex_buffer(vk.geometry_buffer_size_new);

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++)
        vk_update_uniform_descriptor(vk.tess[i].uniform_descriptor, vk.tess[i].vertex_buffer);

    ri.Printf(PRINT_DEVELOPER, "...geometry buffer resized to %iK\n", (int)(vk.geometry_buffer_size / 1024));
}

void vk_wait_idle( void )
{
    VK_REQUIRE_SUCCESS(qvkDeviceWaitIdle(vk.device));
}

void vk_queue_wait_idle( void )
{
	vk_frame_check_result(qvkQueueWaitIdle(vk.queue), "vkQueueWaitIdle");
}

void vk_release_resources( void ) {
    uint32_t i, j;

    vk_wait_idle();

    for (i = 0; i < vk_world.num_image_chunks; i++)
        VK_FREE_MEMORY(vk.device, vk_world.image_chunks[i].memory);

    vk_clean_staging_buffer();

    if (vk.staging_buffer.handle != VK_NULL_HANDLE)
        VK_DESTROY_BUFFER(vk.device, vk.staging_buffer.handle);

    if (vk.staging_buffer.memory != VK_NULL_HANDLE)
        VK_FREE_MEMORY(vk.device, vk.staging_buffer.memory);

#ifdef USE_VBO_SS
    vk_clean_surface_sprites();
#endif
#ifdef USE_VK_LIGHTGRID
	vk_clean_lightgrid();
#endif
#ifdef USE_VBO
	vk_release_vbo();
	vk_release_model_vbo();
#endif
    // vk_destroy_samplers();

    for (i = vk.pipelines_world_base; i < vk.pipelines_count; i++) {
        for (j = 0; j < RENDER_PASS_COUNT; j++) {
            if (vk.pipelines[i].handle[j] != VK_NULL_HANDLE) {
                qvkDestroyPipeline(vk.device, vk.pipelines[i].handle[j], NULL);
                vk.pipelines[i].handle[j] = VK_NULL_HANDLE;
                vk.pipeline_create_count--;
            }
        }
        Com_Memset(&vk.pipelines[i], 0, sizeof(vk.pipelines[0]));
    }
    vk.pipelines_count = vk.pipelines_world_base;

    VK_REQUIRE_SUCCESS(qvkResetDescriptorPool(vk.device, vk.descriptor_pool, 0));

    if (vk_world.num_image_chunks > 1) {
        // if we allocated more than 2 image chunks - use doubled default size
        vk.image_chunk_size = (IMAGE_CHUNK_SIZE * 2);
    }
#if 0 // do not reduce chunk size
    else if (vk_world.num_image_chunks == 1) {
        // otherwise set to default if used less than a half
        if (vk_world.image_chunks[0].used < (IMAGE_CHUNK_SIZE - (IMAGE_CHUNK_SIZE / 10))) {
            vk.image_chunk_size = IMAGE_CHUNK_SIZE;
        }
    }
#endif

    Com_Memset(&vk_world, 0, sizeof(vk_world));

    // Reset geometry buffers offsets
    for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ ) {
        vk.tess[i].vertex_buffer_offset = 0;
        vk.tess[i].indirect_buffer_offset = 0;
    }

    Com_Memset(vk.cmd->buf_offset, 0, sizeof(vk.cmd->buf_offset));
    Com_Memset(vk.cmd->vbo_offset, 0, sizeof(vk.cmd->vbo_offset));

    Com_Memset( &vk.stats, 0, sizeof( vk.stats ) );
}

void vk_end_frame( void )
{
 #ifdef USE_UPLOAD_QUEUE
	VkSemaphore waits[2], signals[2];
    uint32_t wait_count, signal_count; 
	const VkPipelineStageFlags wait_dst_stage_mask[2] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
#else
	const VkPipelineStageFlags wait_dst_stage_mask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
#endif
    VkSubmitInfo submit_info;


    if ( vk.frame_count == 0 )
        return;

    vk.frame_count = 0;
    tr.ss.groups_count = 0;

    if ( vk.geometry_buffer_size_new )
    {
        vk_resize_geometry_buffer();
		// issue: one frame may be lost during video recording
		// solution: re-record all commands again? (might be complicated though)
        return;
    }


    {
        vk.cmd->last_pipeline = VK_NULL_HANDLE; // do not restore clobbered descriptors in vk_bloom()

        if ( vk.bloomActive )
            vk_bloom();

#ifdef USE_RTX
	    if ( vk.rtxActive )
		    vk_rtx_begin_blit();
#endif

        if ( backEnd.screenshotMask && vk.capture.image )
        {
            vk_end_render_pass();

            // render to capture FBO
            vk_begin_render_pass(vk.render_pass.capture.handle, vk.framebuffers.capture, qfalse, gls.captureWidth, gls.captureHeight);
            qvkCmdBindPipeline(vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.capture_pipeline);
            qvkCmdBindDescriptorSets(vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL);

            qvkCmdDraw(vk.cmd->command_buffer, 4, 1, 0, 0);
        }

            if ( vk.cmd->swapchain_image_acquired && backEnd.viewParms.targetCube == NULL ) {
                vk_end_render_pass();

            vk.renderWidth = glConfig.vidWidth;
            vk.renderHeight = glConfig.vidHeight;
            vk.renderScaleX = vk.renderScaleY = 1.0;

            vk_begin_render_pass( vk.render_pass.gamma.handle, vk.framebuffers.gamma,
                qfalse, vk.renderWidth, vk.renderHeight );


#ifdef USE_VK_IMGUI
            VkDescriptorSet *color_image;
            VkPipeline      pipeline;

            switch( vk_imgui_get_render_mode() )
            {
                case 4: 
                    color_image = &vk.ssao.extract.descriptor;
                    pipeline    = vk.ssao.debug.pipeline;
                    break;
                default:
                    color_image = &vk.color_descriptor; 
                    pipeline    = vk.gamma_pipeline;
                    break;
            }
            qvkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline );
            qvkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, color_image, 0, NULL );
#else
            qvkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.gamma_pipeline );
            qvkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL );
#endif

            qvkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

            vk_end_render_pass();

            vk.renderPassIndex = RENDER_PASS_INSPECTOR;
            vk.renderWidth = gls.windowWidth;
            vk.renderHeight = gls.windowHeight;
            vk.renderScaleX = vk.renderScaleY = 1.0;
            vk_begin_render_pass( vk.render_pass.inspector.handle, vk.framebuffers.inspector[vk.cmd->swapchain_image_index],
                qtrue, vk.renderWidth, vk.renderHeight );
#ifdef USE_VK_IMGUI
            vk_imgui_draw();
#endif
        }
    }
    

    vk_end_render_pass();

    vk_frame_check_result(qvkEndCommandBuffer(vk.cmd->command_buffer), "vkEndCommandBuffer");

    // Queue submission and synchronization
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.pNext = NULL;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &vk.cmd->command_buffer;

    wait_count = 0;
    signal_count = 0;
    Com_Memset( signals, NULL, sizeof(signals) );
    Com_Memset( waits, NULL, sizeof(waits) );

#ifdef VK_CUBEMAP
    if ( backEnd.viewParms.targetCube != NULL )
    {
        if ( vk.image_uploaded != VK_NULL_HANDLE )
        {
            waits[wait_count++] = vk.image_uploaded;
            vk.image_uploaded = VK_NULL_HANDLE;
        }
    } else 
#endif
    if ( vk.cmd->swapchain_image_acquired ) {
        signals[signal_count++] = vk.swapchain_rendering_finished[ vk.cmd->swapchain_image_index ];
        waits[wait_count++] = vk.cmd->image_acquired;

#ifdef USE_UPLOAD_QUEUE
		if ( vk.image_uploaded != VK_NULL_HANDLE ) 
        {
			waits[wait_count++] = vk.image_uploaded;
			signals[signal_count++] = vk.cmd->rendering_finished2;
			vk.rendering_finished = vk.cmd->rendering_finished2;
			vk.image_uploaded = VK_NULL_HANDLE;
		} 
        else if ( vk.rendering_finished != VK_NULL_HANDLE ) 
        {
			waits[wait_count++] = vk.rendering_finished;
            signals[signal_count++] = vk.cmd->rendering_finished2;
			vk.rendering_finished = vk.cmd->rendering_finished2;
		}
#endif
    }

	submit_info.waitSemaphoreCount      = wait_count;
	submit_info.pWaitSemaphores         = &waits[0];
	submit_info.pWaitDstStageMask       = &wait_dst_stage_mask[0];
	submit_info.signalSemaphoreCount    = signal_count;
    submit_info.pSignalSemaphores       = &signals[0];

    size_t submit_task = vk_imgui_profiler_start_task( "Submit", RGBA_LE(0x9b59b6ffu) );
    vk_frame_check_result(qvkQueueSubmit( vk.queue, 1, &submit_info, vk.cmd->rendering_finished_fence ), "vkQueueSubmit");
    vk.swapchain_images_inited[ vk.cmd->swapchain_image_index ] = qtrue;
    vk_imgui_profiler_end_task( submit_task );
    vk.cmd->waitForFence = qtrue;

    // presentation may take undefined time to complete, we can't measure it in a reliable way
    backEnd.pc.msec = ri.Milliseconds() - backEnd.pc.msec; 

    vk.renderPassIndex = RENDER_PASS_MAIN;
}

void vk_present_frame( void )
{
	VkPresentInfoKHR present_info;
	VkResult res;

#ifdef VK_CUBEMAP
    if ( backEnd.viewParms.targetCube != nullptr )
        return;
#endif

	if ( !vk.cmd->swapchain_image_acquired )
		return;

	if ( !vk.cmd->waitForFence ) {
		// nothing has been submitted this frame due to geometry buffer overflow?
		return;
	}

	present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present_info.pNext = NULL;
	present_info.waitSemaphoreCount = 1;
	present_info.pWaitSemaphores = &vk.swapchain_rendering_finished[ vk.cmd->swapchain_image_index ];
	present_info.swapchainCount = 1;
	present_info.pSwapchains = &vk.swapchain;
	present_info.pImageIndices = &vk.cmd->swapchain_image_index;
	present_info.pResults = NULL;

    vk.cmd->swapchain_image_acquired = qfalse;

    size_t present_task = vk_imgui_profiler_start_task( "Present", RGBA_LE(0xc0392bffu) );
    res = qvkQueuePresentKHR( vk.queue, &present_info );
    vk_imgui_profiler_end_task( present_task );

    switch ( res ) {
		case VK_SUCCESS:
			break;
		case VK_SUBOPTIMAL_KHR:
		case VK_ERROR_OUT_OF_DATE_KHR:
			// swapchain re-creation needed
			if ( !ri.VK_IsMinimized() )
				vk_restart_swapchain( __func__ );
			break;
		case VK_ERROR_DEVICE_LOST:
		default:
			// or we don't
			ri.Error( ERR_FATAL, "vkQueuePresentKHR returned %s", vk_result_string( res ) );
	}

    #ifdef USE_RTX
        vk.frame_counter++;
    #endif

    vk_imgui_profiler_end_frame();

	// pickup next command buffer for rendering
	vk.cmd_index++;
	vk.cmd_index %= NUM_COMMAND_BUFFERS;
	vk.cmd = &vk.tess[ vk.cmd_index ];
}

static qboolean is_bgr( VkFormat format ) {
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SNORM:
    case VK_FORMAT_B8G8R8A8_UINT:
    case VK_FORMAT_B8G8R8A8_SINT:
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
        return qtrue;
    default:
        return qfalse;
    }
}

void vk_read_pixels( byte *buffer, uint32_t width, uint32_t height )
{
    VkCommandBuffer command_buffer;
    VkDeviceMemory memory;
    VkMemoryRequirements memory_requirements;
    VkMemoryPropertyFlags memory_reqs;
    VkMemoryPropertyFlags memory_flags;
    VkMemoryAllocateInfo alloc_info;
    VkImageSubresource subresource;
    VkSubresourceLayout layout;
    VkImageCreateInfo desc;
    VkImage srcImage;
    VkImageLayout srcImageLayout;
    VkImage dstImage;
    byte *buffer_ptr;
    byte *data;
    uint32_t pixel_width;
    uint32_t i, n;
    qboolean invalidate_ptr;

    if (!buffer || width == 0 || height == 0)
        return;

    if (width > uint32_t(gls.captureWidth) || height > uint32_t(gls.captureHeight) ||
        size_t(width) > SIZE_MAX / 3 / height)
        ri.Error(ERR_DROP, "Vulkan: invalid framebuffer capture dimensions %u x %u", width, height);

    // Levelshots/video commands may arrive before the first submitted frame,
    // or after presentation released the direct-rendered image. Never wait on
    // an unsignaled fence or read an image the presentation engine owns.
    if (!vk.cmd || !vk.cmd->waitForFence || (!vk.fboActive && !vk.cmd->swapchain_image_acquired)) {
        Com_Memset(buffer, 0, size_t(width) * height * 3);
        return;
    }

    vk_frame_check_result(qvkWaitForFences(vk.device, 1, &vk.cmd->rendering_finished_fence, VK_FALSE, 1e12), "vkWaitForFences capture");

    {
        if (vk.capture.image) {
            // dedicated capture buffer
            srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            srcImage = vk.capture.image;
        }
        else {
            srcImageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            srcImage = vk.color_image;
        }
    }

    Com_Memset(&desc, 0, sizeof(desc));

    // Create image in host visible memory to serve as a destination for framebuffer pixels.
    desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = vk.capture_format;
    desc.extent.width = width;
    desc.extent.height = height;
    desc.extent.depth = 1;
    desc.mipLevels = 1;
    desc.arrayLayers = 1;
    desc.samples = VK_SAMPLE_COUNT_1_BIT;
    desc.tiling = VK_IMAGE_TILING_LINEAR;
    desc.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    desc.queueFamilyIndexCount = 0;
    desc.pQueueFamilyIndices = NULL;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkImage createdImage = VK_NULL_HANDLE;
    VK_REQUIRE_SUCCESS(qvkCreateImage(vk.device, &desc, NULL, &createdImage));
    dstImage = createdImage;

    const bool dedicated = vk_image_memory_requirements(dstImage, &memory_requirements);
    VkMemoryDedicatedAllocateInfoKHR dedicatedInfo = {};
    dedicatedInfo.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO_KHR;
    dedicatedInfo.image = dstImage;

    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.pNext = dedicated ? &dedicatedInfo : NULL;
    alloc_info.allocationSize = memory_requirements.size;

    // host_cached bit is desirable for fast reads
    memory_reqs = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    alloc_info.memoryTypeIndex = vk_find_memory_type_lazy(memory_requirements.memoryTypeBits, memory_reqs, &memory_flags);
    if (alloc_info.memoryTypeIndex == ~0) {
        // try less explicit flags, without host_coherent
        memory_reqs = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        alloc_info.memoryTypeIndex = vk_find_memory_type_lazy(memory_requirements.memoryTypeBits, memory_reqs, &memory_flags);
        if (alloc_info.memoryTypeIndex == ~0U) {
            // slowest case
            memory_reqs = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            alloc_info.memoryTypeIndex = vk_find_memory_type_lazy(memory_requirements.memoryTypeBits, memory_reqs, &memory_flags);
            if (alloc_info.memoryTypeIndex == ~0U) {
                ri.Error(ERR_FATAL, "%s(): failed to find matching memory type for image capture", __func__);
            }
        }
    }

    if (memory_flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) {
        invalidate_ptr = qfalse;
    }
    else {
        // according to specification - must be performed if host_coherent is not set
        invalidate_ptr = qtrue;
    }

    VkDeviceMemory allocatedMemory = VK_NULL_HANDLE;
    const VkResult allocationResult = VK_ALLOCATE_MEMORY(vk.device, &alloc_info, &allocatedMemory, "read pixels");
    if (allocationResult != VK_SUCCESS) {
        VK_REQUIRE_SUCCESS(allocationResult);
    }
    memory = allocatedMemory;
    const VkResult bindingResult = qvkBindImageMemory(vk.device, dstImage, memory, 0);
    if (bindingResult != VK_SUCCESS) {
        VK_REQUIRE_SUCCESS(bindingResult);
    }

    command_buffer = vk_begin_command_buffer();

    if (srcImageLayout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        vk_record_image_layout_transition( command_buffer, srcImage, VK_IMAGE_ASPECT_COLOR_BIT,
            srcImageLayout,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            0, 0);
    }

    vk_record_image_layout_transition( command_buffer, dstImage, VK_IMAGE_ASPECT_COLOR_BIT,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, 0 );

    // end_command_buffer( command_buffer );

    // command_buffer = begin_command_buffer();

    if (vk.blitEnabled) {
        VkImageBlit region;

        region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.srcSubresource.mipLevel = 0;
        region.srcSubresource.baseArrayLayer = 0;
        region.srcSubresource.layerCount = 1;
        region.srcOffsets[0].x = 0;
        region.srcOffsets[0].y = 0;
        region.srcOffsets[0].z = 0;
        region.srcOffsets[1].x = width;
        region.srcOffsets[1].y = height;
        region.srcOffsets[1].z = 1;
        region.dstSubresource = region.srcSubresource;
        region.dstOffsets[0] = region.srcOffsets[0];
        region.dstOffsets[1] = region.srcOffsets[1];

        qvkCmdBlitImage(command_buffer, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_NEAREST);

    }
    else {
        VkImageCopy region;

        region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.srcSubresource.mipLevel = 0;
        region.srcSubresource.baseArrayLayer = 0;
        region.srcSubresource.layerCount = 1;
        region.srcOffset.x = 0;
        region.srcOffset.y = 0;
        region.srcOffset.z = 0;
        region.dstSubresource = region.srcSubresource;
        region.dstOffset = region.srcOffset;
        region.extent.width = width;
        region.extent.height = height;
        region.extent.depth = 1;

        qvkCmdCopyImage(command_buffer, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    }

    vk_end_command_buffer( command_buffer, __func__ );

    // Copy data from destination image to memory buffer.
    subresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    subresource.mipLevel = 0;
    subresource.arrayLayer = 0;

    qvkGetImageSubresourceLayout(vk.device, dstImage, &subresource, &layout);

    const VkResult mappingResult = qvkMapMemory(vk.device, memory, 0, VK_WHOLE_SIZE, 0, (void**)&data);
    if (mappingResult != VK_SUCCESS) {
        VK_REQUIRE_SUCCESS(mappingResult);
    }

    if (invalidate_ptr)
    {
        VkMappedMemoryRange range;
        range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        range.pNext = NULL;
        range.memory = memory;
        range.size = VK_WHOLE_SIZE;
        range.offset = 0;
        const VkResult invalidationResult = qvkInvalidateMappedMemoryRanges(vk.device, 1, &range);
        if (invalidationResult != VK_SUCCESS) {
            VK_REQUIRE_SUCCESS(invalidationResult);
        }
    }

    data += layout.offset;

    switch (vk.capture_format) {
        case VK_FORMAT_B4G4R4A4_UNORM_PACK16: pixel_width = 2; break;
        case VK_FORMAT_R16G16B16A16_UNORM: pixel_width = 8; break;
        default: pixel_width = 4; break;
    }

    buffer_ptr = buffer + width * (height - 1) * 3;
    for (i = 0; i < height; i++) {
        switch (pixel_width) {
        case 2: {
            uint16_t* src = (uint16_t*)data;
            for (n = 0; n < width; n++) {
                buffer_ptr[n * 3 + 0] = ((src[n] >> 12) & 0xF) << 4;
                buffer_ptr[n * 3 + 1] = ((src[n] >> 8) & 0xF) << 4;
                buffer_ptr[n * 3 + 2] = ((src[n] >> 4) & 0xF) << 4;
            }
        } break;

        case 4: {
            for (n = 0; n < width; n++) {
                Com_Memcpy(&buffer_ptr[n * 3], &data[n * 4], 3);
                //buffer_ptr[n*3+0] = data[n*4+0];
                //buffer_ptr[n*3+1] = data[n*4+1];
                //buffer_ptr[n*3+2] = data[n*4+2];
            }
        } break;

        case 8: {
            const uint16_t* src = (uint16_t*)data;
            for (n = 0; n < width; n++) {
                buffer_ptr[n * 3 + 0] = src[n * 4 + 0] >> 8;
                buffer_ptr[n * 3 + 1] = src[n * 4 + 1] >> 8;
                buffer_ptr[n * 3 + 2] = src[n * 4 + 2] >> 8;
            }
        } break;
        }
        buffer_ptr -= width * 3;
        data += layout.rowPitch;
    }

    if (is_bgr(vk.capture_format)) {
        buffer_ptr = buffer;
        for (i = 0; i < width * height; i++) {
            byte tmp = buffer_ptr[0];
            buffer_ptr[0] = buffer_ptr[2];
            buffer_ptr[2] = tmp;
            buffer_ptr += 3;
        }
    }

    qvkDestroyImage( vk.device, dstImage, VK_NULL_HANDLE );
    VK_FREE_MEMORY( vk.device, memory );

    // restore previous layout
    if ( srcImageLayout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL ) {
        command_buffer = vk_begin_command_buffer();

        vk_record_image_layout_transition( command_buffer, srcImage, VK_IMAGE_ASPECT_COLOR_BIT,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            srcImageLayout, 0, 0 );

        vk_end_command_buffer( command_buffer, "restore layout" );
    }
}