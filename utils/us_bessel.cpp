//! \file us_bessel.cpp
/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

// C++17 port of musl src/math/j0.c and src/math/j1.c (derived from FreeBSD
// msun /usr/src/lib/msun/src/e_j0.c and e_j1.c / Sun FDLIBM). Those files
// carry the verbatim Sun notice above (as referenced by musl's COPYRIGHT for
// its Sun-derived math files); musl as a whole is MIT-licensed
// (Copyright (c) 2005-2020 Rich Felker, et al.).
//
// Method
//   |x| < 2:  J0 and J1 are rational approximations in x^2;
//             Y0(x) = U(x^2)/V(x^2) + (2/pi) J0(x) ln(x)
//             Y1(x) = x U(x^2)/V(x^2) + (2/pi) (J1(x) ln(x) - 1/x)
//   x >= 2:   Jn(x) = sqrt(2/(pi x)) (Pn(x) cos(xn) - Qn(x) sin(xn))
//             Yn(x) = sqrt(2/(pi x)) (Pn(x) sin(xn) + Qn(x) cos(xn))
//             with x0 = x - pi/4 and x1 = x - 3 pi/4. The sum or difference of
//             sin(x) and cos(x) which would cancel is obtained from
//             sin(x) +- cos(x) = -cos(2x) / (sin(x) -+ cos(x)).

#include "us_bessel.h"
#include "us_calc_fp.h" // floating-point policy

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace
{
const double invsqrtpi = 5.64189583547756279280e-01; // 0x3FE20DD7, 0x50429B6D
const double tpi       = 6.36619772367581382433e-01; // 0x3FE45F30, 0x6DC9C883

// J0: R0/S0 on [0, 2]
const double R02 = 1.56249999999999947958e-02;  // 0x3F8FFFFF, 0xFFFFFFFD
const double R03 = -1.89979294238854721751e-04; // 0xBF28E6A5, 0xB61AC6E9
const double R04 = 1.82954049532700665670e-06;  // 0x3EBEB1D1, 0x0C503919
const double R05 = -4.61832688532103189199e-09; // 0xBE33D5E7, 0x73D63FCE
const double S01 = 1.56191029464890010492e-02;  // 0x3F8FFCE8, 0x82C8C2A4
const double S02 = 1.16926784663337450260e-04;  // 0x3F1EA6D2, 0xDD57DBF4
const double S03 = 5.13546550207318111446e-07;  // 0x3EA13B54, 0xCE84D5A9
const double S04 = 1.16614003333790000205e-09;  // 0x3E1408BC, 0xF4745D8F

// Y0: U/V on [0, 2]
const double u00 = -7.38042951086872317523e-02; // 0xBFB2E4D6, 0x99CBD01F
const double u01 = 1.76666452509181115538e-01;  // 0x3FC69D01, 0x9DE9E3FC
const double u02 = -1.38185671945596898896e-02; // 0xBF8C4CE8, 0xB16CFA97
const double u03 = 3.47453432093683650238e-04;  // 0x3F36C54D, 0x20B29B6B
const double u04 = -3.81407053724364161125e-06; // 0xBECFFEA7, 0x73D25CAD
const double u05 = 1.95590137035022920206e-08;  // 0x3E550057, 0x3B4EABD4
const double u06 = -3.98205194132103398453e-11; // 0xBDC5E43D, 0x693FB3C8
const double v01 = 1.27304834834123699328e-02;  // 0x3F8A1270, 0x91C9C71A
const double v02 = 7.60068627350353253702e-05;  // 0x3F13ECBB, 0xF578C6C1
const double v03 = 2.59150851840457805467e-07;  // 0x3E91642D, 0x7FF202FD
const double v04 = 4.41110311332675467403e-10;  // 0x3DFE5018, 0x3BD6D9EF

// J1: R0/S0 on [0, 2]
const double r00 = -6.25000000000000000000e-02; // 0xBFB00000, 0x00000000
const double r01 = 1.40705666955189706048e-03;  // 0x3F570D9F, 0x98472C61
const double r02 = -1.59955631084035597520e-05; // 0xBEF0C5C6, 0xBA169668
const double r03 = 4.96727999609584448412e-08;  // 0x3E6AAAFA, 0x46CA0BD9
const double s01 = 1.91537599538363460805e-02;  // 0x3F939D0B, 0x12637E53
const double s02 = 1.85946785588630915560e-04;  // 0x3F285F56, 0xB9CDF664
const double s03 = 1.17718464042623683263e-06;  // 0x3EB3BFF8, 0x333F8498
const double s04 = 5.04636257076217042715e-09;  // 0x3E35AC88, 0xC97DFF2C
const double s05 = 1.23542274426137913908e-11;  // 0x3DAB2ACF, 0xCFB97ED8

// Y1: U0/V0 on [0, 2]
const double U0[5] = {
   -1.96057090646238940668e-01, // 0xBFC91866, 0x143CBC8A
   5.04438716639811282616e-02,  // 0x3FA9D3C7, 0x76292CD1
   -1.91256895875763547298e-03, // 0xBF5F55E5, 0x4844F50F
   2.35252600561610495928e-05,  // 0x3EF8AB03, 0x8FA6B88E
   -9.19099158039878874504e-08, // 0xBE78AC00, 0x569105B8
};
const double V0[5] = {
   1.99167318236649903973e-02, // 0x3F94650D, 0x3F4DA9F0
   2.02552581025135171496e-04, // 0x3F2A8C89, 0x6C257764
   1.35608801097516229404e-06, // 0x3EB6C05A, 0x894E8CA6
   6.22741452364621501295e-09, // 0x3E3ABF1D, 0x5BA69A86
   1.66559246207992079114e-11, // 0x3DB25039, 0xDACA772A
};

// P0(x) = 1 + R/S, with R and S polynomials in 1/x^2
const double pR8[6] = {
   // for x in [inf, 8] = 1/[0, 0.125]
   0.00000000000000000000e+00,  // 0x00000000, 0x00000000
   -7.03124999999900357484e-02, // 0xBFB1FFFF, 0xFFFFFD32
   -8.08167041275349795626e+00, // 0xC02029D0, 0xB44FA779
   -2.57063105679704847262e+02, // 0xC0701102, 0x7B19E863
   -2.48521641009428822144e+03, // 0xC0A36A6E, 0xCD4DCAFC
   -5.25304380490729545272e+03, // 0xC0B4850B, 0x36CC643D
};
const double pS8[5] = {
   1.16534364619668181717e+02, // 0x405D2233, 0x07A96751
   3.83374475364121826715e+03, // 0x40ADF37D, 0x50596938
   4.05978572648472545552e+04, // 0x40E3D2BB, 0x6EB6B05F
   1.16752972564375915681e+05, // 0x40FC810F, 0x8F9FA9BD
   4.76277284146730962675e+04, // 0x40E74177, 0x4F2C49DC
};

const double pR5[6] = {
   // for x in [8, 4.5454] = 1/[0.125, 0.22001]
   -1.14125464691894502584e-11, // 0xBDA918B1, 0x47E495CC
   -7.03124940873599280078e-02, // 0xBFB1FFFF, 0xE69AFBC6
   -4.15961064470587782438e+00, // 0xC010A370, 0xF90C6BBF
   -6.76747652265167261021e+01, // 0xC050EB2F, 0x5A7D1783
   -3.31231299649172967747e+02, // 0xC074B3B3, 0x6742CC63
   -3.46433388365604912451e+02, // 0xC075A6EF, 0x28A38BD7
};
const double pS5[5] = {
   6.07539382692300335975e+01, // 0x404E6081, 0x0C98C5DE
   1.05125230595704579173e+03, // 0x40906D02, 0x5C7E2864
   5.97897094333855784498e+03, // 0x40B75AF8, 0x8FBE1D60
   9.62544514357774460223e+03, // 0x40C2CCB8, 0xFA76FA38
   2.40605815922939109441e+03, // 0x40A2CC1D, 0xC70BE864
};

const double pR3[6] = {
   // for x in [4.547, 2.8571] = 1/[0.2199, 0.35001]
   -2.54704601771951915620e-09, // 0xBE25E103, 0x6FE1AA86
   -7.03119616381481654654e-02, // 0xBFB1FFF6, 0xF7C0E24B
   -2.40903221549529611423e+00, // 0xC00345B2, 0xAEA48074
   -2.19659774734883086467e+01, // 0xC035F74A, 0x4CB94E14
   -5.80791704701737572236e+01, // 0xC04D0A22, 0x420A1A45
   -3.14479470594888503854e+01, // 0xC03F72AC, 0xA892D80F
};
const double pS3[5] = {
   3.58560338055209726349e+01, // 0x4041ED92, 0x84077DD3
   3.61513983050303863820e+02, // 0x40769839, 0x464A7C0E
   1.19360783792111533330e+03, // 0x4092A66E, 0x6D1061D6
   1.12799679856907414432e+03, // 0x40919FFC, 0xB8C39B7E
   1.73580930813335754692e+02, // 0x4065B296, 0xFC379081
};

const double pR2[6] = {
   // for x in [2.8570, 2] = 1/[0.3499, 0.5]
   -8.87534333032526411254e-08, // 0xBE77D316, 0xE927026D
   -7.03030995483624743247e-02, // 0xBFB1FF62, 0x495E1E42
   -1.45073846780952986357e+00, // 0xBFF73639, 0x8A24A843
   -7.63569613823527770791e+00, // 0xC01E8AF3, 0xEDAFA7F3
   -1.11931668860356747786e+01, // 0xC02662E6, 0xC5246303
   -3.23364579351335335033e+00, // 0xC009DE81, 0xAF8FE70F
};
const double pS2[5] = {
   2.22202997532088808441e+01, // 0x40363865, 0x908B5959
   1.36206794218215208048e+02, // 0x4061069E, 0x0EE8878F
   2.70470278658083486789e+02, // 0x4070E786, 0x42EA079B
   1.53875394208320329881e+02, // 0x40633C03, 0x3AB6FAFF
   1.46576176948256193810e+01, // 0x402D50B3, 0x44391809
};

// Q0(x) = (-0.125 + R/S) / x
const double qR8[6] = {
   // for x in [inf, 8] = 1/[0, 0.125]
   0.00000000000000000000e+00, // 0x00000000, 0x00000000
   7.32421874999935051953e-02, // 0x3FB2BFFF, 0xFFFFFE2C
   1.17682064682252693899e+01, // 0x40278952, 0x5BB334D6
   5.57673380256401856059e+02, // 0x40816D63, 0x15301825
   8.85919720756468632317e+03, // 0x40C14D99, 0x3E18F46D
   3.70146267776887834771e+04, // 0x40E212D4, 0x0E901566
};
const double qS8[6] = {
   1.63776026895689824414e+02,  // 0x406478D5, 0x365B39BC
   8.09834494656449805916e+03,  // 0x40BFA258, 0x4E6B0563
   1.42538291419120476348e+05,  // 0x41016652, 0x54D38C3F
   8.03309257119514397345e+05,  // 0x412883DA, 0x83A52B43
   8.40501579819060512818e+05,  // 0x4129A66B, 0x28DE0B3D
   -3.43899293537866615225e+05, // 0xC114FD6D, 0x2C9530C5
};

const double qR5[6] = {
   // for x in [8, 4.5454] = 1/[0.125, 0.22001]
   1.84085963594515531381e-11, // 0x3DB43D8F, 0x29CC8CD9
   7.32421766612684765896e-02, // 0x3FB2BFFF, 0xD172B04C
   5.83563508962056953777e+00, // 0x401757B0, 0xB9953DD3
   1.35111577286449829671e+02, // 0x4060E392, 0x0A8788E9
   1.02724376596164097464e+03, // 0x40900CF9, 0x9DC8C481
   1.98997785864605384631e+03, // 0x409F17E9, 0x53C6E3A6
};
const double qS5[6] = {
   8.27766102236537761883e+01,  // 0x4054B1B3, 0xFB5E1543
   2.07781416421392987104e+03,  // 0x40A03BA0, 0xDA21C0CE
   1.88472887785718085070e+04,  // 0x40D267D2, 0x7B591E6D
   5.67511122894947329769e+04,  // 0x40EBB5E3, 0x97E02372
   3.59767538425114471465e+04,  // 0x40E19118, 0x1F7A54A0
   -5.35434275601944773371e+03, // 0xC0B4EA57, 0xBEDBC609
};

const double qR3[6] = {
   // for x in [4.547, 2.8571] = 1/[0.2199, 0.35001]
   4.37741014089738620906e-09, // 0x3E32CD03, 0x6ADECB82
   7.32411180042911447163e-02, // 0x3FB2BFEE, 0x0E8D0842
   3.34423137516170720929e+00, // 0x400AC0FC, 0x61149CF5
   4.26218440745412650017e+01, // 0x40454F98, 0x962DAEDD
   1.70808091340565596283e+02, // 0x406559DB, 0xE25EFD1F
   1.66733948696651168575e+02, // 0x4064D77C, 0x81FA21E0
};
const double qS3[6] = {
   4.87588729724587182091e+01,  // 0x40486122, 0xBFE343A6
   7.09689221056606015736e+02,  // 0x40862D83, 0x86544EB3
   3.70414822620111362994e+03,  // 0x40ACF04B, 0xE44DFC63
   6.46042516752568917582e+03,  // 0x40B93C6C, 0xD7C76A28
   2.51633368920368957333e+03,  // 0x40A3A8AA, 0xD94FB1C0
   -1.49247451836156386662e+02, // 0xC062A7EB, 0x201CF40F
};

const double qR2[6] = {
   // for x in [2.8570, 2] = 1/[0.3499, 0.5]
   1.50444444886983272379e-07, // 0x3E84313B, 0x54F76BDB
   7.32234265963079278272e-02, // 0x3FB2BEC5, 0x3E883E34
   1.99819174093815998816e+00, // 0x3FFFF897, 0xE727779C
   1.44956029347885735348e+01, // 0x402CFDBF, 0xAAF96FE5
   3.16662317504781540833e+01, // 0x403FAA8E, 0x29FBDC4A
   1.62527075710929267416e+01, // 0x403040B1, 0x71814BB4
};
const double qS2[6] = {
   3.03655848355219184498e+01,  // 0x403E5D96, 0xF7C07AED
   2.69348118608049844624e+02,  // 0x4070D591, 0xE4D14B40
   8.44783757595320139444e+02,  // 0x408A6645, 0x22B3BF22
   8.82935845112488550512e+02,  // 0x408B977C, 0x9C5CC214
   2.12666388511798828631e+02,  // 0x406A9553, 0x0E001365
   -5.31095493882666946917e+00, // 0xC0153E6A, 0xF8B32931
};

// P1(x) = 1 + R/S
const double pr8[6] = {
   // for x in [inf, 8] = 1/[0, 0.125]
   0.00000000000000000000e+00, // 0x00000000, 0x00000000
   1.17187499999988647970e-01, // 0x3FBDFFFF, 0xFFFFFCCE
   1.32394806593073575129e+01, // 0x402A7A9D, 0x357F7FCE
   4.12051854307378562225e+02, // 0x4079C0D4, 0x652EA590
   3.87474538913960532227e+03, // 0x40AE457D, 0xA3A532CC
   7.91447954031891731574e+03, // 0x40BEEA7A, 0xC32782DD
};
const double ps8[5] = {
   1.14207370375678408436e+02, // 0x405C8D45, 0x8E656CAC
   3.65093083420853463394e+03, // 0x40AC85DC, 0x964D274F
   3.69562060269033463555e+04, // 0x40E20B86, 0x97C5BB7F
   9.76027935934950801311e+04, // 0x40F7D42C, 0xB28F17BB
   3.08042720627888811578e+04, // 0x40DE1511, 0x697A0B2D
};

const double pr5[6] = {
   // for x in [8, 4.5454] = 1/[0.125, 0.22001]
   1.31990519556243522749e-11, // 0x3DAD0667, 0xDAE1CA7D
   1.17187493190614097638e-01, // 0x3FBDFFFF, 0xE2C10043
   6.80275127868432871736e+00, // 0x401B3604, 0x6E6315E3
   1.08308182990189109773e+02, // 0x405B13B9, 0x452602ED
   5.17636139533199752805e+02, // 0x40802D16, 0xD052D649
   5.28715201363337541807e+02, // 0x408085B8, 0xBB7E0CB7
};
const double ps5[5] = {
   5.92805987221131331921e+01, // 0x404DA3EA, 0xA8AF633D
   9.91401418733614377743e+02, // 0x408EFB36, 0x1B066701
   5.35326695291487976647e+03, // 0x40B4E944, 0x5706B6FB
   7.84469031749551231769e+03, // 0x40BEA4B0, 0xB8A5BB15
   1.50404688810361062679e+03, // 0x40978030, 0x036F5E51
};

const double pr3[6] = {
   // for x in [4.547, 2.8571] = 1/[0.2199, 0.35001]
   3.02503916137373618024e-09, // 0x3E29FC21, 0xA7AD9EDD
   1.17186865567253592491e-01, // 0x3FBDFFF5, 0x5B21D17B
   3.93297750033315640650e+00, // 0x400F76BC, 0xE85EAD8A
   3.51194035591636932736e+01, // 0x40418F48, 0x9DA6D129
   9.10550110750781271918e+01, // 0x4056C385, 0x4D2C1837
   4.85590685197364919645e+01, // 0x4048478F, 0x8EA83EE5
};
const double ps3[5] = {
   3.47913095001251519989e+01, // 0x40416549, 0xA134069C
   3.36762458747825746741e+02, // 0x40750C33, 0x07F1A75F
   1.04687139975775130551e+03, // 0x40905B7C, 0x5037D523
   8.90811346398256432622e+02, // 0x408BD67D, 0xA32E31E9
   1.03787932439639277504e+02, // 0x4059F26D, 0x7C2EED53
};

const double pr2[6] = {
   // for x in [2.8570, 2] = 1/[0.3499, 0.5]
   1.07710830106873743082e-07, // 0x3E7CE9D4, 0xF65544F4
   1.17176219462683348094e-01, // 0x3FBDFF42, 0xBE760D83
   2.36851496667608785174e+00, // 0x4002F2B7, 0xF98FAEC0
   1.22426109148261232917e+01, // 0x40287C37, 0x7F71A964
   1.76939711271687727390e+01, // 0x4031B1A8, 0x177F8EE2
   5.07352312588818499250e+00, // 0x40144B49, 0xA574C1FE
};
const double ps2[5] = {
   2.14364859363821409488e+01, // 0x40356FBD, 0x8AD5ECDC
   1.25290227168402751090e+02, // 0x405F5293, 0x14F92CD5
   2.32276469057162813669e+02, // 0x406D08D8, 0xD5A2DBD9
   1.17679373287147100768e+02, // 0x405D6B7A, 0xDA1884A9
   8.36463893371618283368e+00, // 0x4020BAB1, 0xF44E5192
};

// Q1(x) = (0.375 + R/S) / x
const double qr8[6] = {
   // for x in [inf, 8] = 1/[0, 0.125]
   0.00000000000000000000e+00,  // 0x00000000, 0x00000000
   -1.02539062499992714161e-01, // 0xBFBA3FFF, 0xFFFFFDF3
   -1.62717534544589987888e+01, // 0xC0304591, 0xA26779F7
   -7.59601722513950107896e+02, // 0xC087BCD0, 0x53E4B576
   -1.18498066702429587167e+04, // 0xC0C724E7, 0x40F87415
   -4.84385124285750353010e+04, // 0xC0E7A6D0, 0x65D09C6A
};
const double qs8[6] = {
   1.61395369700722909556e+02,  // 0x40642CA6, 0xDE5BCDE5
   7.82538599923348465381e+03,  // 0x40BE9162, 0xD0D88419
   1.33875336287249578163e+05,  // 0x4100579A, 0xB0B75E98
   7.19657723683240939863e+05,  // 0x4125F653, 0x72869C19
   6.66601232617776375264e+05,  // 0x412457D2, 0x7719AD5C
   -2.94490264303834643215e+05, // 0xC111F969, 0x0EA5AA18
};

const double qr5[6] = {
   // for x in [8, 4.5454] = 1/[0.125, 0.22001]
   -2.08979931141764104297e-11, // 0xBDB6FA43, 0x1AA1A098
   -1.02539050241375426231e-01, // 0xBFBA3FFF, 0xCB597FEF
   -8.05644828123936029840e+00, // 0xC0201CE6, 0xCA03AD4B
   -1.83669607474888380239e+02, // 0xC066F56D, 0x6CA7B9B0
   -1.37319376065508163265e+03, // 0xC09574C6, 0x6931734F
   -2.61244440453215656817e+03, // 0xC0A468E3, 0x88FDA79D
};
const double qs5[6] = {
   8.12765501384335777857e+01,  // 0x405451B2, 0xFF5A11B2
   1.99179873460485964642e+03,  // 0x409F1F31, 0xE77BF839
   1.74684851924908907677e+04,  // 0x40D10F1F, 0x0D64CE29
   4.98514270910352279316e+04,  // 0x40E8576D, 0xAABAD197
   2.79480751638918118260e+04,  // 0x40DB4B04, 0xCF7C364B
   -4.71918354795128470869e+03, // 0xC0B26F2E, 0xFCFFA004
};

const double qr3[6] = {
   // for x in [4.547, 2.8571] = 1/[0.2199, 0.35001]
   -5.07831226461766561369e-09, // 0xBE35CFA9, 0xD38FC84F
   -1.02537829820837089745e-01, // 0xBFBA3FEB, 0x51AEED54
   -4.61011581139473403113e+00, // 0xC01270C2, 0x3302D9FF
   -5.78472216562783643212e+01, // 0xC04CEC71, 0xC25D16DA
   -2.28244540737631695038e+02, // 0xC06C87D3, 0x4718D55F
   -2.19210128478909325622e+02, // 0xC06B66B9, 0x5F5C1BF6
};
const double qs3[6] = {
   4.76651550323729509273e+01,  // 0x4047D523, 0xCCD367E4
   6.73865112676699709482e+02,  // 0x40850EEB, 0xC031EE3E
   3.38015286679526343505e+03,  // 0x40AA684E, 0x448E7C9A
   5.54772909720722782367e+03,  // 0x40B5ABBA, 0xA61D54A6
   1.90311919338810798763e+03,  // 0x409DBC7A, 0x0DD4DF4B
   -1.35201191444307340817e+02, // 0xC060E670, 0x290A311F
};

const double qr2[6] = {
   // for x in [2.8570, 2] = 1/[0.3499, 0.5]
   -1.78381727510958865572e-07, // 0xBE87F126, 0x44C626D2
   -1.02517042607985553460e-01, // 0xBFBA3E8E, 0x9148B010
   -2.75220568278187460720e+00, // 0xC0060484, 0x69BB4EDA
   -1.96636162643703720221e+01, // 0xC033A9E2, 0xC168907F
   -4.23253133372830490089e+01, // 0xC04529A3, 0xDE104AAA
   -2.13719211703704061733e+01, // 0xC0355F36, 0x39CF6E52
};
const double qs2[6] = {
   2.95333629060523854548e+01,  // 0x403D888A, 0x78AE64FF
   2.52981549982190529136e+02,  // 0x406F9F68, 0xDB821CBA
   7.57502834868645436472e+02,  // 0x4087AC05, 0xCE49A0F7
   7.39393205320467245656e+02,  // 0x40871B25, 0x48D4C029
   1.55949003336666123687e+02,  // 0x40637E5E, 0x3C3ED8D4
   -4.95949898822628210127e+00, // 0xC013D686, 0xE71BE86B
};

//! The IEEE-754 binary64 representation of x
std::uint64_t double_bits( double x )
{
   static_assert( std::numeric_limits<double>::is_iec559 && sizeof( double ) == sizeof( std::uint64_t ),
                  "US_Bessel requires IEEE-754 binary64 doubles" );
   std::uint64_t bits = 0;
   std::memcpy( &bits, &x, sizeof( bits ) );
   return bits;
}

//! Sign, exponent and upper 20 mantissa bits of x
std::uint32_t high_word( double x )
{
   return static_cast<std::uint32_t>( double_bits( x ) >> 32 );
}

//! Index of the P/Q table for x >= 2: [8, inf), [4.5454, 8), [2.8571, 4.5454), [2, 2.8571)
int table_index( double x )
{
   const std::uint32_t ix = high_word( x ) & 0x7fffffffU;

   if ( ix >= 0x40200000U )
   {
      return 0;
   }
   if ( ix >= 0x40122E8BU )
   {
      return 1;
   }
   if ( ix >= 0x4006DB6DU )
   {
      return 2;
   }
   return 3;
}

//! 1 + R/S for P0 and P1
double eval_p( double x, const double ( &p )[6], const double ( &q )[5] )
{
   const double z = 1.0 / ( x * x );
   const double r = p[0] + z * ( p[1] + z * ( p[2] + z * ( p[3] + z * ( p[4] + z * p[5] ) ) ) );
   const double s = 1.0 + z * ( q[0] + z * ( q[1] + z * ( q[2] + z * ( q[3] + z * q[4] ) ) ) );
   return 1.0 + r / s;
}

//! (offset + R/S) / x for Q0 and Q1
double eval_q( double x, double offset, const double ( &p )[6], const double ( &q )[6] )
{
   const double z = 1.0 / ( x * x );
   const double r = p[0] + z * ( p[1] + z * ( p[2] + z * ( p[3] + z * ( p[4] + z * p[5] ) ) ) );
   const double s = 1.0 + z * ( q[0] + z * ( q[1] + z * ( q[2] + z * ( q[3] + z * ( q[4] + z * q[5] ) ) ) ) );
   return ( offset + r / s ) / x;
}

double pzero( double x )
{
   switch ( table_index( x ) )
   {
      case 0:
         return eval_p( x, pR8, pS8 );
      case 1:
         return eval_p( x, pR5, pS5 );
      case 2:
         return eval_p( x, pR3, pS3 );
      default:
         return eval_p( x, pR2, pS2 );
   }
}

double qzero( double x )
{
   switch ( table_index( x ) )
   {
      case 0:
         return eval_q( x, -0.125, qR8, qS8 );
      case 1:
         return eval_q( x, -0.125, qR5, qS5 );
      case 2:
         return eval_q( x, -0.125, qR3, qS3 );
      default:
         return eval_q( x, -0.125, qR2, qS2 );
   }
}

double pone( double x )
{
   switch ( table_index( x ) )
   {
      case 0:
         return eval_p( x, pr8, ps8 );
      case 1:
         return eval_p( x, pr5, ps5 );
      case 2:
         return eval_p( x, pr3, ps3 );
      default:
         return eval_p( x, pr2, ps2 );
   }
}

double qone( double x )
{
   switch ( table_index( x ) )
   {
      case 0:
         return eval_q( x, 0.375, qr8, qs8 );
      case 1:
         return eval_q( x, 0.375, qr5, qs5 );
      case 2:
         return eval_q( x, 0.375, qr3, qs3 );
      default:
         return eval_q( x, 0.375, qr2, qs2 );
   }
}

//! J0(x) and Y0(x) for finite x >= 2
void asymptotic0( double x, double& j_out, double& y_out )
{
   const std::uint32_t ix = high_word( x );
   const double        s  = std::sin( x );
   const double        c  = std::cos( x );
   double              cc = s + c;
   double              ss = s - c;
   double              p  = 1.0;
   double              q  = 0.0;

   // Above this limit 2x overflows
   if ( ix < 0x7fe00000U )
   {
      const double z = -std::cos( 2.0 * x );
      if ( s * c < 0.0 )
      {
         cc = z / ss;
      }
      else
      {
         ss = z / cc;
      }

      // For x >= 2^129, P0 is 1 and Q0 is 0 to double precision
      if ( ix < 0x48000000U )
      {
         p = pzero( x );
         q = qzero( x );
      }
   }

   const double scale = invsqrtpi / std::sqrt( x );
   j_out              = scale * ( p * cc - q * ss );
   y_out              = scale * ( p * ss + q * cc );
}

//! J1(x) and Y1(x) for finite x >= 2
void asymptotic1( double x, double& j_out, double& y_out )
{
   const std::uint32_t ix = high_word( x );
   const double        s  = std::sin( x );
   const double        c  = std::cos( x );
   double              cc = s - c;
   double              ss = -s - c;
   double              p  = 1.0;
   double              q  = 0.0;

   // Above this limit 2x overflows
   if ( ix < 0x7fe00000U )
   {
      const double z = std::cos( 2.0 * x );
      if ( s * c > 0.0 )
      {
         cc = z / ss;
      }
      else
      {
         ss = z / cc;
      }

      // For x >= 2^129, P1 is 1 and Q1 is 0 to double precision
      if ( ix < 0x48000000U )
      {
         p = pone( x );
         q = qone( x );
      }
   }

   const double scale = invsqrtpi / std::sqrt( x );
   j_out              = scale * ( p * cc - q * ss );
   y_out              = scale * ( p * ss + q * cc );
}

//! Y0(x) for every x outside of [2, inf), given j0x = J0(x)
double y0_below_two( double x, double j0x )
{
   const std::uint64_t bits = double_bits( x );
   const std::uint32_t ix   = static_cast<std::uint32_t>( bits >> 32 );

   // y0(+-0) = -inf, y0(x < 0) = NaN, y0(inf) = 0, y0(NaN) = NaN
   if ( ( bits << 1 ) == 0 )
   {
      return -std::numeric_limits<double>::infinity();
   }
   if ( ( ix >> 31 ) != 0 )
   {
      return std::numeric_limits<double>::quiet_NaN();
   }
   if ( ix >= 0x7ff00000U )
   {
      return 1.0 / x;
   }

   if ( ix >= 0x3e400000U ) // x >= 2^-27
   {
      const double z = x * x;
      const double u = u00 + z * ( u01 + z * ( u02 + z * ( u03 + z * ( u04 + z * ( u05 + z * u06 ) ) ) ) );
      const double v = 1.0 + z * ( v01 + z * ( v02 + z * ( v03 + z * v04 ) ) );
      return u / v + tpi * ( j0x * std::log( x ) );
   }
   return u00 + tpi * std::log( x );
}

//! Y1(x) for every x outside of [2, inf), given j1x = J1(x)
double y1_below_two( double x, double j1x )
{
   const std::uint64_t bits = double_bits( x );
   const std::uint32_t ix   = static_cast<std::uint32_t>( bits >> 32 );

   // y1(+-0) = -inf, y1(x < 0) = NaN, y1(inf) = 0, y1(NaN) = NaN
   if ( ( bits << 1 ) == 0 )
   {
      return -std::numeric_limits<double>::infinity();
   }
   if ( ( ix >> 31 ) != 0 )
   {
      return std::numeric_limits<double>::quiet_NaN();
   }
   if ( ix >= 0x7ff00000U )
   {
      return 1.0 / x;
   }

   if ( ix < 0x3c900000U ) // x < 2^-54
   {
      return -tpi / x;
   }
   const double z = x * x;
   const double u = U0[0] + z * ( U0[1] + z * ( U0[2] + z * ( U0[3] + z * U0[4] ) ) );
   const double v = 1.0 + z * ( V0[0] + z * ( V0[1] + z * ( V0[2] + z * ( V0[3] + z * V0[4] ) ) ) );
   return x * ( u / v ) + tpi * ( j1x * std::log( x ) - 1.0 / x );
}
} // namespace

namespace US_Bessel
{
double j0( double x )
{
   const std::uint32_t ix = high_word( x ) & 0x7fffffffU;

   // j0(+-inf) = 0, j0(NaN) = NaN
   if ( ix >= 0x7ff00000U )
   {
      return 1.0 / ( x * x );
   }
   x = std::fabs( x );

   if ( ix >= 0x40000000U ) // |x| >= 2
   {
      double j = 0.0;
      double y = 0.0;
      asymptotic0( x, j, y );
      return j;
   }

   // 1 - x^2/4 + x^2 R(x^2)/S(x^2)
   if ( ix >= 0x3f200000U ) // |x| >= 2^-13
   {
      const double z = x * x;
      const double r = z * ( R02 + z * ( R03 + z * ( R04 + z * R05 ) ) );
      const double s = 1.0 + z * ( S01 + z * ( S02 + z * ( S03 + z * S04 ) ) );
      return ( 1.0 + x / 2.0 ) * ( 1.0 - x / 2.0 ) + z * ( r / s );
   }

   // 1 - x^2/4, without underflow
   if ( ix >= 0x38000000U ) // |x| >= 2^-127
   {
      x = 0.25 * x * x;
   }
   return 1.0 - x;
}

double y0( double x )
{
   if ( x >= 2.0 && std::isfinite( x ) )
   {
      double j = 0.0;
      double y = 0.0;
      asymptotic0( x, j, y );
      return y;
   }
   return y0_below_two( x, j0( x ) );
}

double j1( double x )
{
   const std::uint32_t hx = high_word( x );
   const std::uint32_t ix = hx & 0x7fffffffU;

   // j1(+-inf) = 0, j1(NaN) = NaN
   if ( ix >= 0x7ff00000U )
   {
      return 1.0 / ( x * x );
   }

   if ( ix >= 0x40000000U ) // |x| >= 2
   {
      double j = 0.0;
      double y = 0.0;
      asymptotic1( std::fabs( x ), j, y );
      return ( hx >> 31 ) != 0 ? -j : j;
   }

   double z = x; // for |x| < 2^-127, avoiding underflow
   if ( ix >= 0x38000000U )
   {
      const double x2 = x * x;
      const double r  = x2 * ( r00 + x2 * ( r01 + x2 * ( r02 + x2 * r03 ) ) );
      const double s  = 1.0 + x2 * ( s01 + x2 * ( s02 + x2 * ( s03 + x2 * ( s04 + x2 * s05 ) ) ) );
      z               = r / s;
   }
   return ( 0.5 + z ) * x;
}

double y1( double x )
{
   if ( x >= 2.0 && std::isfinite( x ) )
   {
      double j = 0.0;
      double y = 0.0;
      asymptotic1( x, j, y );
      return y;
   }
   return y1_below_two( x, j1( x ) );
}

void j0y0( double x, double& j0_out, double& y0_out )
{
   if ( x >= 2.0 && std::isfinite( x ) )
   {
      asymptotic0( x, j0_out, y0_out );
      return;
   }
   const double j = j0( x );
   y0_out         = y0_below_two( x, j );
   j0_out         = j;
}

void j1y1( double x, double& j1_out, double& y1_out )
{
   if ( x >= 2.0 && std::isfinite( x ) )
   {
      asymptotic1( x, j1_out, y1_out );
      return;
   }
   const double j = j1( x );
   y1_out         = y1_below_two( x, j );
   j1_out         = j;
}
} // namespace US_Bessel
