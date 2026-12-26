; $MODE = "UniformRegister"
; $UNIFORM_VARS[0].name = "place"
; $UNIFORM_VARS[0].type = "float4"
; $UNIFORM_VARS[0].count = 4
; $UNIFORM_VARS[0].offset = 0
; $UNIFORM_VARS[0].block = -1
; $ATTRIB_VARS[0].name = "position"
; $ATTRIB_VARS[0].type = "float4"
; $ATTRIB_VARS[0].location = 0
; $ATTRIB_VARS[1].name = "color0"
; $ATTRIB_VARS[1].type = "float4"
; $ATTRIB_VARS[1].location = 1
; $ATTRIB_VARS[2].name = "color1"
; $ATTRIB_VARS[2].type = "float4"
; $ATTRIB_VARS[2].location = 2
; $ATTRIB_VARS[3].name = "tex0"
; $ATTRIB_VARS[3].type = "float4"
; $ATTRIB_VARS[3].location = 3
; $ATTRIB_VARS[4].name = "tex1"
; $ATTRIB_VARS[4].type = "float4"
; $ATTRIB_VARS[4].location = 4
; $ATTRIB_VARS[5].name = "tex2"
; $ATTRIB_VARS[5].type = "float4"
; $ATTRIB_VARS[5].location = 5
; $ATTRIB_VARS[6].name = "tex3"
; $ATTRIB_VARS[6].type = "float4"
; $ATTRIB_VARS[6].location = 6
; $ATTRIB_VARS[7].name = "tex4"
; $ATTRIB_VARS[7].type = "float4"
; $ATTRIB_VARS[7].location = 7
; $ATTRIB_VARS[8].name = "tex5"
; $ATTRIB_VARS[8].type = "float4"
; $ATTRIB_VARS[8].location = 8
; $ATTRIB_VARS[9].name = "tex6"
; $ATTRIB_VARS[9].type = "float4"
; $ATTRIB_VARS[9].location = 9
; $ATTRIB_VARS[10].name = "tex7"
; $ATTRIB_VARS[10].type = "float4"
; $ATTRIB_VARS[10].location = 10
; $SPI_VS_OUT_CONFIG.VS_EXPORT_COUNT = 9
; $NUM_SPI_VS_OUT_ID = 3
; $SPI_VS_OUT_ID[0].SEMANTIC_0 = 0
; $SPI_VS_OUT_ID[0].SEMANTIC_1 = 1
; $SPI_VS_OUT_ID[0].SEMANTIC_2 = 2
; $SPI_VS_OUT_ID[0].SEMANTIC_3 = 3
; $SPI_VS_OUT_ID[1].SEMANTIC_0 = 4
; $SPI_VS_OUT_ID[1].SEMANTIC_1 = 5
; $SPI_VS_OUT_ID[1].SEMANTIC_2 = 6
; $SPI_VS_OUT_ID[1].SEMANTIC_3 = 7
; $SPI_VS_OUT_ID[2].SEMANTIC_0 = 8
; $SPI_VS_OUT_ID[2].SEMANTIC_1 = 9

00 CALL_FS NO_BARRIER
01 ALU: ADDR(32) CNT(16)
      0  x: DOT4 R0.x, R1.x, C0.x
         y: DOT4 ____, R1.y, C0.y
         z: DOT4 ____, R1.z, C0.z
         w: DOT4 ____, R1.w, C0.w
      1  x: DOT4 ____, R1.x, C1.x
         y: DOT4 R0.y, R1.y, C1.y
         z: DOT4 ____, R1.z, C1.z
         w: DOT4 ____, R1.w, C1.w
      2  x: DOT4 ____, R1.x, C2.x
         y: DOT4 ____, R1.y, C2.y
         z: DOT4 R0.z, R1.z, C2.z
         w: DOT4 ____, R1.w, C2.w
      3  x: DOT4 ____, R1.x, C3.x
         y: DOT4 ____, R1.y, C3.y
         z: DOT4 ____, R1.z, C3.z
         w: DOT4 R0.w, R1.w, C3.w
02 EXP_DONE: POS0, R0
03 EXP: PARAM0, R2 NO_BARRIER
04 EXP: PARAM1, R3 NO_BARRIER
05 EXP: PARAM2, R4 NO_BARRIER
06 EXP: PARAM3, R5 NO_BARRIER
07 EXP: PARAM4, R6 NO_BARRIER
08 EXP: PARAM5, R7 NO_BARRIER
09 EXP: PARAM6, R8 NO_BARRIER
10 EXP: PARAM7, R9 NO_BARRIER
11 EXP: PARAM8, R10 NO_BARRIER
12 EXP_DONE: PARAM9, R11 NO_BARRIER
END_OF_PROGRAM
