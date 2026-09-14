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

typedef struct vk_attach_desc_s {
    VkImage                 descriptor;
    VkImageView             *image_view;
    VkImageViewType         viewType;
    VkImageUsageFlags       usage;
    VkMemoryRequirements    reqs;
    uint32_t                memoryTypeIndex;
    VkDeviceSize            memory_offset;
    VkImageAspectFlags      aspect_flags;
    VkAccessFlags           access_flags;
    VkImageLayout           image_layout;
    VkFormat                image_format;
} vk_attach_desc_t;

static vk_attach_desc_t attachments[MAX_ATTACHMENTS_IN_POOL + 1]; // +1 for SSAA
static uint32_t num_attachments = 0;

static void vk_clear_attachment_pool( void )
{
    num_attachments = 0;
}

static void vk_create_attachment_image_view(VkImage image, VkImageView* image_view, VkImageViewType viewType, VkFormat format, VkImageAspectFlags aspect_flags, int layer )
{
    VkImageViewCreateInfo desc;

    desc.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;
    desc.image = image;
    desc.viewType = viewType;
    desc.format = format;
    desc.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
    desc.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
    desc.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
    desc.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
    desc.subresourceRange.aspectMask = aspect_flags;
    desc.subresourceRange.baseMipLevel = 0;
    desc.subresourceRange.levelCount = 1;
    desc.subresourceRange.baseArrayLayer = MAX( ( layer - 1 ), 0 );
    desc.subresourceRange.layerCount = ( viewType == VK_IMAGE_VIEW_TYPE_CUBE ) ? 6 : 1;

    VK_CHECK(qvkCreateImageView(vk.device, &desc, NULL, image_view));
}

static void vk_alloc_attachment_memory( void )
{
    VkMemoryDedicatedAllocateInfoKHR alloc_info2;
    VkMemoryAllocateInfo alloc_info;
    VkCommandBuffer command_buffer;
    VkDeviceMemory memory;
    VkDeviceSize offset;
    uint32_t memoryTypeBits;
    uint32_t memoryTypeIndex;
    uint32_t i;
    int layer;

    if (num_attachments == 0) {
        return;
    }

    if (vk.image_memory_count >= ARRAY_LEN(vk.image_memory)) {
        ri.Error(ERR_DROP, "vk.image_memory_count == %i", (int)ARRAY_LEN(vk.image_memory));
    }

    memoryTypeBits = ~0U;
    offset = 0;

    for (i = 0; i < num_attachments; i++) {
#ifdef MIN_IMAGE_ALIGN
        VkDeviceSize alignment = MAX(attachments[i].reqs.alignment, MIN_IMAGE_ALIGN);
#else
        VkDeviceSize alignment = attachments[i].reqs.alignment;
#endif
        memoryTypeBits &= attachments[i].reqs.memoryTypeBits;
        offset = PAD(offset, alignment);
        attachments[i].memory_offset = offset;
        offset += attachments[i].reqs.size;
#ifdef _DEBUG
        vk_debug(va("[%i] type %i, size %i, align %i\n", i,
            attachments[i].reqs.memoryTypeBits,
            (int)attachments[i].reqs.size,
            (int)attachments[i].reqs.alignment));
#endif
    }

    if (num_attachments == 1 && attachments[0].usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) {
        // try lazy memory
        memoryTypeIndex = vk_find_memory_type_lazy(memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, NULL);
        if (memoryTypeIndex == ~0U) {
            memoryTypeIndex = vk_find_memory_type(memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        }
    }
    else {
        memoryTypeIndex = vk_find_memory_type(memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    }

#ifdef _DEBUG
    vk_debug(va("memory type bits: %04x\n", memoryTypeBits));
    vk_debug(va("memory type index: %04x\n", memoryTypeIndex));
    vk_debug(va("total size: %i\n", (int)offset));
#endif

    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.pNext = NULL;
    alloc_info.allocationSize = offset;
    alloc_info.memoryTypeIndex = memoryTypeIndex;

    if (num_attachments == 1) {
        if (vk.dedicatedAllocation) {
            Com_Memset(&alloc_info2, 0, sizeof(alloc_info2));
            alloc_info2.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO_KHR;
            alloc_info2.image = attachments[0].descriptor;
            alloc_info.pNext = &alloc_info2;
        }
    }

    // allocate and bind memory
    VK_ALLOCATE_MEMORY_CHECK(vk.device, &alloc_info, &memory, "attachment memory");

    vk.image_memory[vk.image_memory_count++] = memory;

    for ( i = 0; i < num_attachments; i++ ) {
        VkImageViewType viewType = attachments[i].viewType; // preserve original type

        VK_CHECK(qvkBindImageMemory(vk.device, attachments[i].descriptor, memory, attachments[i].memory_offset));

        layer = 0;
        while ( qtrue ) {
            // create color image view
            vk_create_attachment_image_view(attachments[i].descriptor, attachments[i].image_view + layer,
                viewType, attachments[i].image_format, attachments[i].aspect_flags, layer
            );
        
            // discard if not a cube or the 6th face/layer view has been created
            if ( attachments[i].viewType != VK_IMAGE_VIEW_TYPE_CUBE || layer == 6 )
                break;

            // create a view for each face/layer with view type VK_IMAGE_VIEW_TYPE_2D
            viewType = VK_IMAGE_VIEW_TYPE_2D;
            layer++;
        }
    }

    // perform layout transition
    command_buffer = vk_begin_command_buffer();
    for (i = 0; i < num_attachments; i++) {
        vk_record_image_layout_transition( command_buffer, 
            attachments[i].descriptor, 
            attachments[i].aspect_flags,
            VK_IMAGE_LAYOUT_UNDEFINED,
            attachments[i].image_layout, 
            0, 0 );
    }
    vk_end_command_buffer( command_buffer, __func__ );

    num_attachments = 0;
}

static void vk_get_image_memory_requirements( VkImage image, VkMemoryRequirements *memory_requirements )
{
    if (vk.dedicatedAllocation) {
        VkMemoryRequirements2KHR memory_requirements2;
        VkImageMemoryRequirementsInfo2KHR image_requirements2;
        VkMemoryDedicatedRequirementsKHR mem_req2;

        Com_Memset(&mem_req2, 0, sizeof(mem_req2));
        mem_req2.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS_KHR;

        image_requirements2.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2_KHR;
        image_requirements2.image = image;
        image_requirements2.pNext = NULL;

        Com_Memset(&memory_requirements2, 0, sizeof(memory_requirements2));
        memory_requirements2.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2_KHR;
        memory_requirements2.pNext = &mem_req2;

        qvkGetImageMemoryRequirements2KHR(vk.device, &image_requirements2, &memory_requirements2);

        *memory_requirements = memory_requirements2.memoryRequirements;
    }
    else {
        qvkGetImageMemoryRequirements(vk.device, image, memory_requirements);
    }
}

static void vk_add_attachment_desc( VkImage desc, VkImageView *image_view, VkImageUsageFlags usage, VkMemoryRequirements *reqs, 
    VkFormat image_format, VkImageAspectFlags aspect_flags, VkImageLayout image_layout, VkImageViewType view_type )
{
    if (num_attachments >= ARRAY_LEN(attachments)) {
        ri.Error(ERR_FATAL, "Attachments array overflow: max attachments: %d while %d given", (int)ARRAY_LEN(vk.image_memory), num_attachments);
    }
    else {
        attachments[num_attachments].descriptor = desc;
        attachments[num_attachments].image_view = image_view;
        attachments[num_attachments].viewType = view_type;
        attachments[num_attachments].usage = usage;
        attachments[num_attachments].reqs = *reqs;
        attachments[num_attachments].aspect_flags = aspect_flags;
        attachments[num_attachments].image_layout = image_layout;
        attachments[num_attachments].image_format = image_format;
        attachments[num_attachments].memory_offset = 0;
        num_attachments++;
    }
}

static void create_color_attachment( uint32_t width, uint32_t height, VkSampleCountFlagBits samples, VkFormat format,
    VkImageUsageFlags usage, VkImage *image, VkImageView *image_view, VkImageLayout image_layout, qboolean multisample, 
    VkImageCreateFlags flags )
{
    VkImageCreateInfo desc;
    VkMemoryRequirements memory_requirements;

    if (multisample && !(usage & VK_IMAGE_USAGE_SAMPLED_BIT))
        usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;

    vk_debug("Create color image: %d x %d. \n", width, height);

    desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = flags;
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = format;
    desc.extent.width = width;
    desc.extent.height = height;
    desc.extent.depth = 1;
    desc.mipLevels = 1;
    desc.arrayLayers = ( flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT ) ? 6 : 1;
    desc.samples = samples;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
    desc.usage = usage;
    desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    desc.queueFamilyIndexCount = 0;
    desc.pQueueFamilyIndices = NULL;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VK_CHECK(qvkCreateImage(vk.device, &desc, NULL, image));

    vk_get_image_memory_requirements(*image, &memory_requirements);

    VkImageViewType view_type = VK_IMAGE_VIEW_TYPE_2D;

    if ( flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT )
        view_type = VK_IMAGE_VIEW_TYPE_CUBE;

    vk_add_attachment_desc( *image, image_view, usage, &memory_requirements, format, VK_IMAGE_ASPECT_COLOR_BIT, image_layout, view_type );
}

static void create_depth_attachment( uint32_t width, uint32_t height, VkSampleCountFlagBits samples, 
    VkImage *image, VkImageView *image_view, qboolean allowTransient, qboolean allowSampled )
{
    VkImageCreateInfo desc;
    VkMemoryRequirements memory_requirements;
    VkImageAspectFlags image_aspect_flags;

    vk_debug("Create depth image: %d x %d. \n", width, height);

    desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = vk.depth_format;
    desc.extent.width = width;
    desc.extent.height = height;
    desc.extent.depth = 1;
    desc.mipLevels = 1;
    desc.arrayLayers = 1;
    desc.samples = samples;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
	desc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if ( allowSampled ) {
        desc.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    }
	if ( allowTransient && !allowSampled ) {
		desc.usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
	}
    desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    desc.queueFamilyIndexCount = 0;
    desc.pQueueFamilyIndices = NULL;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    image_aspect_flags = VK_IMAGE_ASPECT_DEPTH_BIT;
    if ( glConfig.stencilBits > 0 )
        image_aspect_flags |= VK_IMAGE_ASPECT_STENCIL_BIT;

    VK_CHECK(qvkCreateImage(vk.device, &desc, NULL, image));

    vk_get_image_memory_requirements(*image, &memory_requirements);


    vk_add_attachment_desc( *image, image_view, desc.usage, &memory_requirements, vk.depth_format, image_aspect_flags, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_VIEW_TYPE_2D );
}

void vk_create_attachments( void )
{
    uint32_t i;

    vk_clear_attachment_pool();

    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

    if ( vk.bloomActive ) {
        uint32_t width = gls.captureWidth;
        uint32_t height = gls.captureHeight;

        create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.bloom_format,
            usage, &vk.bloom_image[0], &vk.bloom_image_view[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

        for ( i = 1; i < ARRAY_LEN(vk.bloom_image); i += 2 ) {
            width /= 2;
            height /= 2;
            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.bloom_format,
                usage, &vk.bloom_image[i + 0], &vk.bloom_image_view[i + 0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.bloom_format,
                usage, &vk.bloom_image[i + 1], &vk.bloom_image_view[i + 1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
        }
    }

    // cubemap
    if ( vk.cubemapActive ) {
        usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

        create_color_attachment( REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
            usage, &vk.cubeMap.color_image, &vk.cubeMap.color_image_view[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT );

        create_depth_attachment( REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE, VK_SAMPLE_COUNT_1_BIT,
                &vk.cubeMap.depth_image, &vk.cubeMap.depth_image_view, qtrue, qfalse );
        
        usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }

    if( vk.dglowActive ){
        uint32_t width = gls.captureWidth;
        uint32_t height = gls.captureHeight;

        create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
            usage, &vk.dglow_image[0], &vk.dglow_image_view[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

        if( vk.msaaActive ){
            create_color_attachment( width, height, (VkSampleCountFlagBits)vkSamples, vk.color_format,
            usage, &vk.dglow_msaa_image, &vk.dglow_msaa_image_view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, qfalse, 0 );          
        }

        for ( i = 1; i < ARRAY_LEN(vk.dglow_image); i += 2 ) {
            width /= 2;
            height /= 2;
            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
                usage, &vk.dglow_image[i + 0], &vk.dglow_image_view[i + 0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
                usage, &vk.dglow_image[i + 1], &vk.dglow_image_view[i + 1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
        }
    }

    // post-processing / msaa-resolve. usage 21
#ifdef USE_RTX
    VkImageUsageFlags usage_rtx = (VkImageUsageFlags)(usage | VK_IMAGE_USAGE_TRANSFER_DST_BIT);

    create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
        usage_rtx, &vk.color_image, &vk.color_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
#else
    create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
        usage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, &vk.color_image, &vk.color_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
#endif

    // gamma image
    create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
        usage, &vk.gamma_image, &vk.gamma_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

    // screenmap  usage 20
    usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

    if ( vk.screenMapSamples > VK_SAMPLE_COUNT_1_BIT ) {
        create_color_attachment( vk.screenMapWidth, vk.screenMapHeight, (VkSampleCountFlagBits)vk.screenMapSamples, vk.color_format,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, &vk.screenMap.color_image_msaa, &vk.screenMap.color_image_view_msaa, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, qtrue, 0 );
    }

        // screenmap/msaa-resolve
        create_color_attachment( vk.screenMapWidth, vk.screenMapHeight, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
            usage, &vk.screenMap.color_image, &vk.screenMap.color_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

        // screenmap depth
        create_depth_attachment( vk.screenMapWidth, vk.screenMapHeight, (VkSampleCountFlagBits)vk.screenMapSamples,
            &vk.screenMap.depth_image, &vk.screenMap.depth_image_view, qtrue, qfalse );
        
        // refraction
        if ( vk.refractionActive )
		{
            uint32_t width = gls.captureWidth / REFRACTION_EXTRACT_SCALE;
            uint32_t height = gls.captureHeight / REFRACTION_EXTRACT_SCALE;

            usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.capture_format,
                usage, &vk.refraction_extract_image, &vk.refraction_extract_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );  
        }

        // MSAA
        if (vk.msaaActive) {
            create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, (VkSampleCountFlagBits)vkSamples, vk.color_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                &vk.msaa_image, &vk.msaa_image_view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, qtrue, 0 );
        }

    // SSAA
    if ( r_ext_supersample->integer ) {
        // capture buffer
        usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        create_color_attachment( gls.captureWidth, gls.captureHeight, VK_SAMPLE_COUNT_1_BIT, vk.capture_format,
            usage, &vk.capture.image, &vk.capture.image_view , VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, qfalse, 0 );
    }

    // depth
    {
	    const qboolean allowSampled = (vk.ssaoActive) ? qtrue : qfalse;
	    const qboolean allowTransient = (vk.fboActive && ( vk.bloomActive || vk.dglowActive || vk.ssaoActive)) ? qfalse : qtrue;

        create_depth_attachment( glConfig.vidWidth, glConfig.vidHeight, (VkSampleCountFlagBits)vkSamples,
            &vk.depth.image, &vk.depth.image_view, allowTransient, allowSampled );
    }

#ifdef USE_VK_PBR
    // depth extract
    if ( vk.depth.extract.enabled )
    {
        create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 
            &vk.depth.extract.image, &vk.depth.extract.image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
    }

    #ifdef VK_PBR_BRDFLUT
        // BRDF LUT
        if( vk.cubemapActive ) {
            uint32_t size = 512;
            create_color_attachment( size, size, VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R16G16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.brdflut_image, &vk.brdflut_image_view , VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
        }
    #endif
    #ifdef USE_VK_SSAO
        // SSAO
        if ( vk.ssaoActive ) 
        {
            uint32_t width = glConfig.vidWidth;
            uint32_t height = glConfig.vidHeight;

            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.ssao_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 
                &vk.ssao.extract.image, &vk.ssao.extract.image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.ssao_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.ssao.blur.image, &vk.ssao.blur.image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
        }
    #endif
#endif

    vk_alloc_attachment_memory();

    for ( i = 0; i < vk.image_memory_count; i++ )
    {
        VK_SET_OBJECT_NAME( vk.image_memory[i], va("framebuffer memory chunk %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_DEVICE_MEMORY_EXT );
    }

    VK_SET_OBJECT_NAME( vk.depth.image, "depth attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.depth.image_view, "depth attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
#ifdef USE_VK_PBR
    if ( vk.depth.image && vk.depth.extract.enabled ) {
        vk_create_attachment_image_view(vk.depth.image, &vk.depth.sampler_view, VK_IMAGE_VIEW_TYPE_2D, vk.depth_format, VK_IMAGE_ASPECT_DEPTH_BIT, 0);
        VK_SET_OBJECT_NAME( vk.depth.sampler_view, "depth sampler view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }
    VK_SET_OBJECT_NAME( vk.depth.extract.image, "depth extract image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.depth.extract.image_view, "depth extract image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
#endif

    VK_SET_OBJECT_NAME( vk.color_image, "color image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.color_image_view, "color image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.gamma_image, "gamma image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.gamma_image_view, "gamma image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.msaa_image, "color msaa image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.msaa_image_view, "color msaa view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.refraction_extract_image, "refraction extract attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.refraction_extract_image_view, "refraction extract attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.capture.image, "capture image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.capture.image_view, "capture image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    for ( i = 0; i < ARRAY_LEN(vk.bloom_image); i++ )
    {
        VK_SET_OBJECT_NAME( vk.bloom_image[i], va("bloom attachment %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.bloom_image_view[i], va("bloom attachment %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }

    for ( i = 0; i < ARRAY_LEN(vk.dglow_image); i++ )
    {
        VK_SET_OBJECT_NAME( vk.dglow_image[i], va("dglow attachment %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.dglow_image_view[i], va("dglow attachment view %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }
    VK_SET_OBJECT_NAME( vk.dglow_msaa_image, "msaa dglow attachment %i", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.dglow_msaa_image_view, "msaa dglow attachment view %i", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

#ifdef VK_PBR_BRDFLUT
    VK_SET_OBJECT_NAME( vk.brdflut_image, "brdf lut image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.brdflut_image_view, "brdf lut image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
#endif

    VK_SET_OBJECT_NAME( vk.cubeMap.color_image, "cubemap image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );

    for ( i = 0; i < ARRAY_LEN(vk.cubeMap.color_image_view); i++) {
        VK_SET_OBJECT_NAME( vk.cubeMap.color_image_view[i], va("cubemap image view %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }

    VK_SET_OBJECT_NAME( vk.cubeMap.depth_image, "cubemap depth image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.cubeMap.depth_image_view, "cubemap depth image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

#ifdef USE_VK_SSAO
    // SSAO
    if ( vk.ssaoActive ) 
    {
        VK_SET_OBJECT_NAME(vk.ssao.extract.image, "ssao image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT);
        VK_SET_OBJECT_NAME(vk.ssao.extract.image_view, "ssao image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT);
        VK_SET_OBJECT_NAME(vk.ssao.blur.image, "ssao blur image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT);
        VK_SET_OBJECT_NAME(vk.ssao.blur.image_view, "ssao blur image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT);
    }
#endif
}

void vk_clear_depthstencil_attachments( qboolean clear_stencil ) {
    VkClearAttachment attachment;
    VkClearRect clear_rect[1];

    if ( !vk.active )
        return;

    if ( vk_world.dirty_depth_attachment == 0 )
        return;

    attachment.colorAttachment = 0;
#ifdef USE_REVERSED_DEPTH
    attachment.clearValue.depthStencil.depth = 0.0f;
#else
    attachment.clearValue.depthStencil.depth = 1.0f;
#endif
    attachment.clearValue.depthStencil.stencil = 0;

    if ( clear_stencil && glConfig.stencilBits > 0 ) {
        attachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    else {
        attachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    }

    get_scissor_rect( &clear_rect[0].rect );
    clear_rect[0].baseArrayLayer = 0;
    clear_rect[0].layerCount = 1;

    qvkCmdClearAttachments( vk.cmd->command_buffer, 1, &attachment, 1, clear_rect );
}

void vk_clear_color_attachments( const vec4_t color )
{
    VkClearAttachment attachment;
    VkClearRect clear_rect;

    if ( !vk.active )
        return;

    attachment.colorAttachment = 0;
    attachment.clearValue.color.float32[0] = color[0];
    attachment.clearValue.color.float32[1] = color[1];
    attachment.clearValue.color.float32[2] = color[2];
    attachment.clearValue.color.float32[3] = color[3];
    attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;

    get_scissor_rect( &clear_rect.rect );
    clear_rect.baseArrayLayer = 0;
    clear_rect.layerCount = 1;

    qvkCmdClearAttachments( vk.cmd->command_buffer, 1, &attachment, 1, &clear_rect );
}

void vk_destroy_attachments( void )
{
    uint32_t i;

    // depth
    if ( vk.depth.image ) {
        qvkDestroyImage(vk.device, vk.depth.image, NULL);
        qvkDestroyImageView(vk.device, vk.depth.image_view, NULL);
        vk.depth.image      = VK_NULL_HANDLE;
        vk.depth.image_view = VK_NULL_HANDLE;
    }

    // depth sampler
    if ( vk.depth.sampler_view ) {
        qvkDestroyImageView(vk.device, vk.depth.sampler_view, NULL);
        vk.depth.sampler_view = VK_NULL_HANDLE;
    }

    // MSAA
    if (vk.msaa_image) {
        qvkDestroyImage(vk.device, vk.msaa_image, NULL);
        qvkDestroyImageView(vk.device, vk.msaa_image_view, NULL);
        vk.msaa_image = VK_NULL_HANDLE;
        vk.msaa_image_view = VK_NULL_HANDLE;
    }

    // color
    if (vk.color_image) {
        qvkDestroyImage(vk.device, vk.color_image, NULL);
        qvkDestroyImageView(vk.device, vk.color_image_view, NULL);
        vk.color_image = VK_NULL_HANDLE;
        vk.color_image_view = VK_NULL_HANDLE;
    }

    // gamma
    if (vk.gamma_image) {
        qvkDestroyImage(vk.device, vk.gamma_image, NULL);
        qvkDestroyImageView(vk.device, vk.gamma_image_view, NULL);
        vk.gamma_image = VK_NULL_HANDLE;
        vk.gamma_image_view = VK_NULL_HANDLE;
    }

    // color copy
    if (vk.refraction_extract_image) {
        qvkDestroyImage(vk.device, vk.refraction_extract_image, NULL);
        qvkDestroyImageView(vk.device, vk.refraction_extract_image_view, NULL);
        vk.refraction_extract_image = VK_NULL_HANDLE;
        vk.refraction_extract_image_view = VK_NULL_HANDLE;
    }

    // bloom
    if (vk.bloom_image[0]) {
        for (i = 0; i < ARRAY_LEN(vk.bloom_image); i++) {
            qvkDestroyImage(vk.device, vk.bloom_image[i], NULL);
            qvkDestroyImageView(vk.device, vk.bloom_image_view[i], NULL);
            vk.bloom_image[i] = VK_NULL_HANDLE;
            vk.bloom_image_view[i] = VK_NULL_HANDLE;
        }
    }

    // screenmap
    if (vk.screenMap.color_image) {
        qvkDestroyImage(vk.device, vk.screenMap.color_image, NULL);
        qvkDestroyImageView(vk.device, vk.screenMap.color_image_view, NULL);
        vk.screenMap.color_image = VK_NULL_HANDLE;
        vk.screenMap.color_image_view = VK_NULL_HANDLE;
    }

    if (vk.screenMap.color_image_msaa) {
        qvkDestroyImage(vk.device, vk.screenMap.color_image_msaa, NULL);
        qvkDestroyImageView(vk.device, vk.screenMap.color_image_view_msaa, NULL);
        vk.screenMap.color_image_msaa = VK_NULL_HANDLE;
        vk.screenMap.color_image_view_msaa = VK_NULL_HANDLE;
    }

    if (vk.screenMap.depth_image) {
        qvkDestroyImage(vk.device, vk.screenMap.depth_image, NULL);
        qvkDestroyImageView(vk.device, vk.screenMap.depth_image_view, NULL);
        vk.screenMap.depth_image = VK_NULL_HANDLE;
        vk.screenMap.depth_image_view = VK_NULL_HANDLE;
    }

    if (vk.capture.image) {
        qvkDestroyImage(vk.device, vk.capture.image, NULL);
        qvkDestroyImageView(vk.device, vk.capture.image_view, NULL);
        vk.capture.image = VK_NULL_HANDLE;
        vk.capture.image_view = VK_NULL_HANDLE;
    }

    // dynamic glow
    if ( vk.dglow_image[0] ) {
        for ( i = 0; i < ARRAY_LEN(vk.dglow_image); i++ ) {
            qvkDestroyImage( vk.device, vk.dglow_image[i], NULL );
            qvkDestroyImageView( vk.device, vk.dglow_image_view[i], NULL );
            vk.dglow_image[i] = VK_NULL_HANDLE;
            vk.dglow_image_view[i] = VK_NULL_HANDLE;
        }
    }

    if ( vk.dglow_msaa_image_view ) {
        qvkDestroyImage(vk.device, vk.dglow_msaa_image, NULL);
        qvkDestroyImageView(vk.device, vk.dglow_msaa_image_view, NULL);
        vk.dglow_msaa_image = VK_NULL_HANDLE;
        vk.dglow_msaa_image_view = VK_NULL_HANDLE;
    }

#ifdef USE_VK_PBR
    // depth extract
    if ( vk.depth.extract.image ) {
        qvkDestroyImage(vk.device, vk.depth.extract.image, NULL);
        qvkDestroyImageView(vk.device, vk.depth.extract.image_view, NULL);
        vk.depth.extract.image      = VK_NULL_HANDLE;
        vk.depth.extract.image_view = VK_NULL_HANDLE;
    }

#ifdef VK_PBR_BRDFLUT
    if ( vk.brdflut_image_view ) {
        qvkDestroyImage(vk.device, vk.brdflut_image, NULL);
        qvkDestroyImageView(vk.device, vk.brdflut_image_view, NULL);
        vk.brdflut_image = VK_NULL_HANDLE;
        vk.brdflut_image_view = VK_NULL_HANDLE;
    }
#endif

    // render world to cubemap
    if ( vk.cubeMap.color_image ) {
        qvkDestroyImage(vk.device, vk.cubeMap.color_image, NULL);
        vk.cubeMap.color_image = VK_NULL_HANDLE;
    }
    
    for ( i = 0; i < ARRAY_LEN(vk.cubeMap.color_image_view); i++) {      
        qvkDestroyImageView(vk.device, vk.cubeMap.color_image_view[i], NULL);
        vk.cubeMap.color_image_view[i] = VK_NULL_HANDLE;
    }

    if ( vk.cubeMap.depth_image ) {
        qvkDestroyImage(vk.device, vk.cubeMap.depth_image, NULL);
        qvkDestroyImageView(vk.device, vk.cubeMap.depth_image_view, NULL);
        vk.cubeMap.depth_image = VK_NULL_HANDLE;
        vk.cubeMap.depth_image_view = VK_NULL_HANDLE;
    }
	
#ifdef USE_VK_SSAO
    // SSAO
    if (vk.ssaoActive)
    {
        if ( vk.ssao.extract.image ) {
            qvkDestroyImage( vk.device, vk.ssao.extract.image, NULL );
            qvkDestroyImageView( vk.device, vk.ssao.extract.image_view, NULL );
            vk.ssao.extract.image = VK_NULL_HANDLE;
            vk.ssao.extract.image_view = VK_NULL_HANDLE;
        }

        if ( vk.ssao.blur.image ) {
            qvkDestroyImage( vk.device, vk.ssao.blur.image, NULL );
            qvkDestroyImageView( vk.device, vk.ssao.blur.image_view, NULL );
            vk.ssao.blur.image = VK_NULL_HANDLE;
            vk.ssao.blur.image_view = VK_NULL_HANDLE;
        }
    }
#endif
#endif

    // image memory
    for (i = 0; i < vk.image_memory_count; i++) {
        VK_FREE_MEMORY(vk.device, vk.image_memory[i]);
    }

    vk.image_memory_count = 0;
}
