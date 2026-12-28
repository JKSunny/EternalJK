#ifndef SHADER_COLOR_GLSL
#define SHADER_COLOR_GLSL

#define CGEN_BAD                        0
#define CGEN_IDENTITY_LIGHTING			1
#define CGEN_IDENTITY					2
#define CGEN_ENTITY						3
#define CGEN_ONE_MINUS_ENTITY			4
#define CGEN_EXACT_VERTEX				5
#define CGEN_VERTEX						6
#define CGEN_ONE_MINUS_VERTEX			7
#define CGEN_WAVEFORM					8
#define CGEN_LIGHTING_DIFFUSE			9
#define CGEN_LIGHTING_DIFFUSE_ENTITY	10
#define CGEN_FOG						11
#define CGEN_CONST						12
#define CGEN_LIGHTMAPSTYLE				13
#define CGEN_DISINTEGRATION_1			14
#define CGEN_DISINTEGRATION_2			15

#define AGEN_LIGHTING_SPECULAR			6
#define AGEN_PORTAL						8

#if defined(SHADER_FRAG)
    #if defined(SHADER_BASE_COLOR)
        void CalcBaseColors( in vec2 texCoord0, out vec4 color0, out vec4 color1, out vec4 color2, 
                             out vec3 diffuse0, out vec3 diffuse1, out vec3 diffuse2, out vec4 base )
        {
            vec4 texel0, texel1, texel2;

            texel0 = texture(texture0, texCoord0); // frag_tex_coord0
            diffuse0 = texel0.rgb;

			#if defined(USE_TX1)
				texel1 = texture(texture1, frag_tex_coord1);
				diffuse1 = texel1.rgb;
			#endif

			#if defined(USE_TX2)
				texel2 = texture(texture2, frag_tex_coord2);
				diffuse2 = texel2.rgb;
			#endif

			#ifdef USE_CL0_IDENT
				color0 = texel0 * vec4( identity_color );
			#else
				color0 = texel0* frag_color0;
			#endif

			#if defined(USE_TX2)
				#ifdef USE_CL2
					// soecial blend modes for non-identity colors
					if ( tex_mode == 1 || tex_mode == 2 )
					{
						// add
						color1 = texel1 * frag_color1;
						color2 = texel2 * frag_color2;

						base = vec4( color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a );
					}
					else if ( tex_mode == 3 )
					{
						// modulate by alpha
						color1 = texel1 * frag_color1;
						color2 = texel2 * frag_color2;

						color0 *= color0.a;
						color1 *= color1.a;
						color2 *= color2.a;
						base = vec4( color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a );
					}
					else if ( tex_mode == 4 )
					{
						// modulate by 1.0-alpha
						color1 = texel1 * frag_color1;
						color2 = texel2 * frag_color2;

						color0 *= 1.0-color0.a;
						color1 *= 1.0-color1.a;
						color2 *= 1.0-color2.a;
						base = vec4( color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a );
					}
					else if ( tex_mode == 5 )
					{
						// mix by src alpha
						color1 = texel1 * frag_color1;
						color2 = texel2 * frag_color2;

						//base = mix( color0, color1, color1.a );
						//base = mix( base, color2, color2.a );
						base = mix( mix( color0, color1, color1.a ), color2, color2.a );
					}
					else if ( tex_mode == 6 )
					{
						// mix by 1-src alpha
						color1 = texel1 * frag_color1;
						color2 = texel2 * frag_color2;

						//base = mix( color1, color0, color1.a );
						//base = mix( color2, base, color2.a );
						base = mix( color2, mix( color1, color0, color1.a ), color2.a );
					}
					else if ( tex_mode == 7 ) // 0 + 2x GLS_DSTBLEND_SRC_ALPHA | GLS_SRCBLEND_DST_COLOR
					{
						color1 = texel1 * frag_color1;
						color2 = texel2 * frag_color2;

						base = (color2 + color2.a) * (color1 + color1.a) * color0;
					}
					else
					{
						color1 = texel1 * frag_color1;
						color2 = texel2 * frag_color2;
						base = color0 * color1 * color2;
					}
				#else
					// triple-texture blending
					if ( tex_mode == 1 )
					{
						// add (identity)
						color1 = texel1;
						color2 = texel2;
						base = vec4(color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a);
					}
					else if ( tex_mode == 2 )
					{
						// add
						color1 = texel1 * frag_color0;
						color2 = texel2 * frag_color0;
						base = vec4(color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a);
					}
					else
					{
						// default case, modulate
						color1 = texel1;
						color2 = texel2;
						base = color0 * color1 * color2;
					}
				#endif 
			#elif defined(USE_TX1)
				#ifdef USE_CL1
					// soecial blend modes for non-identity colors
					if ( tex_mode == 1 || tex_mode == 2 )
					{
						// add
						color1 = texel1 * frag_color1;
						base = vec4( color0.rgb + color1.rgb, color0.a * color1.a );
					}
					else if ( tex_mode == 3 ) // 2x GLS_DSTBLEND_ONE | GLS_SRCBLEND_SRC_ALPHA
					{
						// modulate by alpha
						color1 = texel1 * frag_color1;
						color0 *= color0.a;
						color1 *= color1.a;
						base = vec4( color0.rgb + color1.rgb, color0.a * color1.a );
					}
					else if ( tex_mode == 4 ) // 2x GLS_DSTBLEND_ONE | GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA
					{
						// modulate by 1.0-alpha
						color1 = texel1 * frag_color1;
						color0 *= 1.0-color0.a;
						color1 *= 1.0-color1.a;
						base = vec4( color0.rgb + color1.rgb, color0.a * color1.a );
					}
					else if ( tex_mode == 5 ) // 0 + GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_SRCBLEND_SRC_ALPHA
					{
						// mix by src alpha
						color1 = texel1 * frag_color1;
						base = mix( color0, color1, color1.a );
					}
					else if ( tex_mode == 6 ) // 0 + GLS_DSTBLEND_SRC_ALPHA | GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA
					{
						// mix by 1-src alpha
						color1 = texel1 * frag_color1;
						base = mix( color1, color0, color1.a );
					}
					else if ( tex_mode == 7 ) // 0 + GLS_DSTBLEND_SRC_ALPHA | GLS_SRCBLEND_DST_COLOR
					{
						// modulate color1 by color0
						// moduleta color0 by color1.alpha
						color1 = texel1 * frag_color1;
						base = (color1 + color1.a) * color0;
					}
					else
					{
						// default case, modulate
						color1 = texel1 * frag_color1;
						base = color0 * color1;
					}
				#else
					// double-texture blending
					if ( tex_mode == 1 )
					{
						// add (identity)
						color1 = texel1;
						base = vec4(color0.rgb + color1.rgb, color0.a * color1.a);
					}
					else if ( tex_mode == 2 )
					{
						// add
						color1 = texel1 * frag_color0;
						base = vec4(color0.rgb + color1.rgb, color0.a * color1.a);
					}
					else // default case
					{
						// modulate
						color1 = texel1;
						base = color0 * color1;
					}
				#endif // !USE_CL1
			#endif // !USE_TX1
		}
	#endif

	#if defined(USE_VBO_MODEL)
		bool needsShading( in int rgbType )
		{
			return rgbType >= CGEN_LIGHTING_DIFFUSE &&
				   rgbType != CGEN_FOG &&
				   rgbType != CGEN_CONST &&
				   rgbType != CGEN_LIGHTMAPSTYLE;
		}

		float CalcLightAttenuation(float point, float normDist)
		{
			// zero light at 1.0, approximating q3 style
			// also don't attenuate directional light
			float attenuation = ( 0.5 * normDist - 1.5 ) * point + 1.0;
			return clamp( attenuation, 0.0, 1.0 );
		}
	#endif
#endif

#if defined(SHADER_VERT) && defined(USE_VBO_MODEL)
	vec4 CalcColor( in int index, in vec3 position, in vec3 normal )
	{
		vec4 color = u_global.bundle[index].baseColor;
		// ~sunny, tess.vertexColors is not uploaded to GPU for VBO models.
		// eventually this might be required, unless for VBO models its always identity ..
		//
		// previous behaivior:
		// vec3 _in_color = vec3(0.0); // unused vertColor
	    // vec4 color = u_global.bundle[index].vertColor * _in_color + u_global.bundle[index].baseColor;

		switch ( u_global.bundle[index].rgbGen )
		{
			case CGEN_EXACT_VERTEX:
				color += u_global.bundle[index].vertColor; // white model vertices; preserve explicit alpha
				break;
			case CGEN_VERTEX:
				color += u_global.bundle[index].vertColor; // tr.identityLight, with separately prepared alpha
				break;
			case CGEN_ONE_MINUS_VERTEX:
				color += u_global.bundle[index].vertColor;
				break;
			case CGEN_DISINTEGRATION_1:
			{
				vec3 delta = u_global.disintegration.origin - position;
				float sqrDistance = dot( delta, delta );

				if ( sqrDistance < u_global.disintegration.threshold )
					color *= 0.0;
				else if ( sqrDistance < u_global.disintegration.threshold + 60.0 )
					color *= vec4( 0.0, 0.0, 0.0, 1.0 );
				else if ( sqrDistance < u_global.disintegration.threshold + 150.0 )
					color *= vec4( 0.435295, 0.435295, 0.435295, 1.0 );
				else if ( sqrDistance < u_global.disintegration.threshold + 180.0 )
					color *= vec4( 0.6862745, 0.6862745, 0.6862745, 1.0 );

				return color;
			}
			case CGEN_DISINTEGRATION_2:
			{
				vec3 delta = u_global.disintegration.origin - position;
				float sqrDistance = dot( delta, delta );

				if ( sqrDistance < u_global.disintegration.threshold )
					return vec4(0.0);

				return color;
			}
		}

		switch ( u_global.bundle[index].alphaGen ) {
			case AGEN_LIGHTING_SPECULAR:
			{
				vec3 viewer = normalize( u_entity.localViewOrigin.xyz - position );
				vec3 lightDirection = ( transpose(u_entity.modelMatrix) * vec4( u_entity.localLightOrigin.xyz, 0.0 ) ).xyz;
				vec3 reflected = -reflect( lightDirection, normal );
				color.a = clamp( dot( reflected, normalize( viewer ) ), 0.0, 1.0 );
				color.a *= color.a;
				color.a *= color.a;
				break;
			}
			case AGEN_PORTAL:
			{
				vec3 viewer = normalize( u_entity.localViewOrigin.xyz - position );
				color.a = clamp( length( viewer ) / u_global.portalRange, 0.0, 1.0 );
				break;
			}
		}

		return color;
	}
#endif

#endif
