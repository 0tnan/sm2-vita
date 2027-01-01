	/* Body of the CPU path's vertex shader: the GIF packet the microprogram
	 * built (GS screen coordinates, STQ, RGBA) passed through. K = copy_consts(). */
	oPos = float4(aXYZ.x * K[0].x + K[0].y, aXYZ.y * K[0].z + K[0].w, aXYZ.z * K[1].x, 1.0);
	oSTQ = aSTQ;
	oCol = aCol;
