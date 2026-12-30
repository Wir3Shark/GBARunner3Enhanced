#pragma once

// Fixed sampling experiment, independent of guest game, display mode,
// camera movement, and sprites/HUD. Both BG and OBJ map each visible
// output pixel to the same source coordinate under the integer affine
// model. Normal-affine OBJ bounding boxes clip the overlapping tile
// margins; lower OAM indices have priority. No runtime layout changes.
// 252x169 viewport: 3 columns and 1 row smaller than motion Fit.
inline constexpr int kCoherentFitLeft=2;
inline constexpr int kCoherentFitTop=11;
inline constexpr int kCoherentFitWidth=252;
inline constexpr int kCoherentFitHeight=169;
inline constexpr int kCoherentFitStepX=243;
inline constexpr int kCoherentFitStepY=241;
inline constexpr int kCoherentFitRefX=208;
inline constexpr int kCoherentFitRefY=240;
struct CoherentFitTile
{
    int source, size, center, matrix;
};
inline constexpr int kCoherentFitPa[]={241,233,222,243,256};
inline constexpr int kCoherentFitPd[]={241,256};
inline constexpr CoherentFitTile kCoherentFitColumns[]={
    {0,32,16,0},{8,32,24,1},{16,32,32,2},{40,64,75,3},
    {96,64,134,3},{152,64,193,3},{192,32,217,2},{208,32,236,4},
};
inline constexpr CoherentFitTile kCoherentFitRows[]={
    {0,32,16,0},{0,64,33,0},{32,64,67,0},
    {64,64,101,0},{96,64,135,0},{128,32,153,1},
};
