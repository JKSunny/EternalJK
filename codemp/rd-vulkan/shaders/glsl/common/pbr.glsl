#ifndef SHADER_PBR_GLSL
#define SHADER_PBR_GLSL

#if defined(PER_PIXEL_LIGHTING)
	float WrapLambert( in float NL, in float w )
	{
		return clamp((NL + w) / pow(1.0 + w, 2.0), 0.0, 1.0);
	}

	vec3 Diffuse_Lambert(in vec3 DiffuseColor)
	{
		return DiffuseColor * (1.0 / M_PI);
	}

	vec3 CalcNormal( in vec3 vertexNormal, in vec4 vertexTangent, in vec2 frag_tex_coord )
	{
		if ( normal_texture_set > -1 ) {
			vec3 biTangent = vertexTangent.w * cross(vertexNormal, vertexTangent.xyz);
			vec3 n = texture(normal_texture, frag_tex_coord).agb - vec3(0.5);

			n.xy *= u_global.normalScale.xy;
			n.z = sqrt(clamp((0.25 - n.x * n.x) - n.y * n.y, 0.0, 1.0));
			n = n.x * vertexTangent.xyz + n.y * biTangent + n.z * vertexNormal;

			return normalize(n);
		}
	
		else
			return normalize(vertexNormal);
	}

	vec3 CalcDiffuse( in vec3 diffuse, in float NE, in float NL,
		in float LH, in float roughness )
	{
		return Diffuse_Lambert(diffuse);
	}

	vec3 F_Schlick( in vec3 SpecularColor, in float VH )
	{
		float Fc = pow(1 - VH, 5);
		return clamp(50.0 * SpecularColor.g, 0.0, 1.0) * Fc + (1 - Fc) * SpecularColor; //hacky way to decide if reflectivity is too low (< 2%)
	}

	float D_GGX( in float NH, in float a )
	{
		float a2 = a * a;
		float d = (NH * a2 - NH) * NH + 1;
		return a2 / (M_PI * d * d);
	}

	// Appoximation of joint Smith term for GGX
	// [Heitz 2014, "Understanding the Masking-Shadowing Function in Microfacet-Based BRDFs"]
	float V_SmithJointApprox( in float a, in float NV, in float NL )
	{
		float Vis_SmithV = NL * (NV * (1 - a) + a);
		float Vis_SmithL = NV * (NL * (1 - a) + a);
		return 0.5 * (1.0 / (Vis_SmithV + Vis_SmithL));
	}

	vec3 CalcSpecular( in vec3 specular, in float NH, in float NL,
		in float NE, float LH, in float VH, in float roughness )
	{
		vec3  F = F_Schlick(specular, VH);
		float D = D_GGX(NH, roughness);
		float V = V_SmithJointApprox(roughness, NE, NL);

		return D * F * V;
	}

	vec3 CalcIBLContribution( in float roughness, in vec3 N, in vec3 E, in vec3 viewDir,
		in float NE, in vec3 specular )
	{
		vec3 R = reflect(-E, N);
		R.y *= -1.0f;
	

		// parallax corrected cubemap (cheaper trick)
		// from http://seblagarde.wordpress.com/2012/09/29/image-based-lighting-approaches-and-parallax-corrected-cubemap/
		vec3 parallax = u_global.cubemapInfo.xyz + u_global.cubemapInfo.w * viewDir;
		vec3 cubeLightColor = textureLod(env_texture, R - parallax, roughness * 6).rgb * 1.0;
		vec2 EnvBRDF = texture(brdflut_texture, vec2(NE, 1.0 - roughness)).rg;

		return cubeLightColor * (specular.rgb * EnvBRDF.x + EnvBRDF.y);
	}

	#ifdef VK_DLIGHT_GPU
		float CalcLightAttenuation(float normDist)
		{
			// zero light at 1.0, approximating q3 style
			float attenuation = 0.5 * normDist - 0.5;
			return clamp(attenuation, 0.0, 1.0);
		}

		vec3 CalcDynamicLightContribution(
			in float roughness,
			in vec3 N,
			in vec3 E,
			in vec3 viewOrigin,
			in vec3 viewDir,
			in float NE,
			in vec3 diffuse,
			in vec3 specular,
			in vec3 vertexNormal )
		{
			vec3 outColor = vec3(0.0);
			vec3 position = viewOrigin - viewDir;

			for ( int i = 0; i < u_lights.num_lights; i++ )
			{
				#if 0
					if ( ( u_LightMask & ( 1 << i ) ) == 0 ) {
						continue;
					}
				#endif

				vkUniformLightEntry_t light = u_lights.light[i];

				vec3  L  = light.origin.xyz - position;
				float sqrLightDist = dot(L, L);

				// sunny, skip if light is out of radius
				float radiusSqr = light.radius * light.radius;
				if (sqrLightDist > radiusSqr) {
					continue;
				}

				float attenuation = CalcLightAttenuation(light.radius * light.radius / sqrLightDist);

				// sunny, skip lights with negligible intensity
				if (attenuation < 0.001) {
					continue;
				}

				L /= sqrt(sqrLightDist);

				vec3  H  = normalize(L + E);
				float NL = clamp(dot(N, L), 0.0, 1.0);
				float LH = clamp(dot(L, H), 0.0, 1.0);
				float NH = clamp(dot(N, H), 0.0, 1.0);
				float VH = clamp(dot(E, H), 0.0, 1.0);

				vec3 reflectance = diffuse + CalcSpecular(specular, NH, NL, NE, LH, VH, roughness);

				outColor += light.color * reflectance * attenuation * NL;
			}

			return outColor;
		}
	#endif

	// ported from xenjk/rend2:
	// rend2's parallax (lightall.glsl RayIntersectDisplaceMap / GetParallaxOffset. The
	// normal-height texture's view puts the height (alpha) in .r; rend2 flips it to depth at upload
	float parallaxDepthAt( const vec2 uv, const vec2 dx, const vec2 dy )
	{
		return 1.0 - textureGrad( normal_texture, uv, dx, dy ).r;
	}

	float RayIntersectDisplaceMap( in vec2 inDp, in vec2 ds, in float parallaxBias,
		in vec2 dx, in vec2 dy, in int linearSearchSteps, in int binarySearchSteps )
	{
		vec2 dp = fract( inDp - parallaxBias * ds );

		// current size of search window
		float size = 1.0 / float( linearSearchSteps );

		// current depth position
		float depth = 0.0;

		// best match found (starts with last position 1.0)
		float bestDepth = 1.0;

		// try sampling at least one border pixel
		vec2 tMin = ( vec2( 0.0 ) - dp ) / ds;
		vec2 tMax = ( vec2( 1.0 ) - dp ) / ds;
		vec2 t = max( tMin, tMax );
		float tExit = min( t.x, t.y );
		float stepFraction = fract( tExit / size ) * size;
		depth -= size - stepFraction;

		// search front to back for first point inside object
		for ( int i = 0; i < linearSearchSteps; ++i )
		{
			depth += size;
			if ( depth >= parallaxDepthAt( dp + ds * depth, dx, dy ) )
			{
				bestDepth = depth;	// store best depth
				break;
			}
		}

		depth = bestDepth;

		// recurse around first point (depth) for closest match
		for ( int i = 0; i < binarySearchSteps; ++i )
		{
			size *= 0.5;
			if ( depth >= parallaxDepthAt( dp + ds * depth, dx, dy ) )
			{
				bestDepth = depth;
				depth -= 2.0 * size;
			}
			depth += size;
		}

		float beforeDepth = parallaxDepthAt( dp + ds * ( depth - size ), dx, dy ) - depth + size;
		float afterDepth  = parallaxDepthAt( dp + ds * depth, dx, dy ) - depth;
		float deltaDepth = beforeDepth - afterDepth;
		float weight = deltaDepth > 0.0 ? beforeDepth / deltaDepth : 0.0;
		bestDepth += weight * size;

		return bestDepth - parallaxBias;
	}

	vec2 GetParallaxOffset( in vec2 texCoords )
	{
		// tangent-space view direction (rend2 computes it per vertex), with rend2's correction for non-square maps
		vec3 T = var_Tangent.xyz;
		vec3 Nv = var_Normal.xyz;
		vec3 B = cross( Nv, T ) * var_Tangent.w;
		vec3 tangentDir = vec3( dot( var_ViewDir.xyz, T ), dot( var_ViewDir.xyz, B ), dot( var_ViewDir.xyz, Nv ) );
		vec2 normalSize = vec2( textureSize( normal_texture, 0 ) );
		float normalMapAspect = normalSize.y / normalSize.x;
		tangentDir *= vec3( max( 1.0, normalMapAspect ), max( 1.0, 1.0 / normalMapAspect ), 1.0 );

		vec3 offsetDir = normalize( tangentDir );
		offsetDir.xy *= -u_global.normalScale.a / offsetDir.z;
		// gradients before any branch: derivatives are undefined in divergent control flow
		vec2 dx = dFdx( texCoords );
		vec2 dy = dFdy( texCoords );

		if ( normal_texture_set == 2 ) {
			// optimized/fast: the deepest point shifts the texture by length(offsetDir.xy) in UV. Below about one
			// screen pixel parallax cannot show: fade it out there and skip the search. Where it shows, about one
			// linear step per two pixels of shift.
			float uvPerPixel = max( length( dx ), length( dy ) );
			float shiftPx = length( offsetDir.xy ) / max( uvPerPixel, 1e-9 );
			float fade = smoothstep( 0.5, 1.5, shiftPx );
			if ( fade <= 0.0 )
				return vec2( 0.0 );
			int linearSteps = int( clamp( ceil( shiftPx * 0.5 ), 4.0, 16.0 ) );
			return fade * offsetDir.xy * RayIntersectDisplaceMap( texCoords, offsetDir.xy, u_global.parallaxBias,
				dx, dy, linearSteps, 5 );
		}
		return offsetDir.xy * RayIntersectDisplaceMap( texCoords, offsetDir.xy, u_global.parallaxBias, dx, dy, 16, 8 );
	}
#endif

#endif