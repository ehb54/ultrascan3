#include "qt_test_base.h"
#include "us_constants.h"
#include "us_model.h"
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <QXmlStreamWriter>
#include <cmath>

using ::qt_matchers::QStringContains;
using ::qt_matchers::QStringEq;

namespace
{
// Coefficients at 20 C in water, from the definitions: R T with R = R_GC and T = K20, density
// DENS_20W, and viscosity VISC_20W in centipoise (0.01 * VISC_20W poise, the cgs unit).
const double kRT = R_GC * K20;

// Frictional coefficient of a sphere of the given molar mass and vbar: 6 pi eta r, where
// 4/3 pi r^3 = vbar * mw / N_A.
double       sphereFriction( double mw, double vbar )
{
   const double r = std::cbrt( 3.0 * vbar * mw / ( 4.0 * M_PI * AVOGADRO ) );
   return 6.0 * M_PI * ( 0.01 * VISC_20W ) * r;
}

// Svedberg equation:  s / D = M ( 1 - vbar rho ) / ( R T ).
void expectSvedbergRelation( const US_Model::SimulationComponent& sc )
{
   const double expected = sc.mw * ( 1.0 - sc.vbar20 * DENS_20W ) / kRT;
   EXPECT_NEAR( sc.s / sc.D, expected, 1e-12 * expected );
}

// Stokes-Einstein:  D = R T / ( N_A f ).
void expectStokesEinsteinRelation( const US_Model::SimulationComponent& sc )
{
   const double expected = kRT / ( AVOGADRO * sc.f );
   EXPECT_NEAR( sc.D, expected, 1e-12 * expected );
}

// Molar mass and f/f0 fix f, then D and s, in closed form.
void expectCoefficientsOfMwAndFf0( const US_Model::SimulationComponent& sc, double mw, double f_f0, double vbar )
{
   const double f = f_f0 * sphereFriction( mw, vbar );
   const double D = kRT / ( AVOGADRO * f );
   const double s = mw * ( 1.0 - vbar * DENS_20W ) / ( AVOGADRO * f );
   EXPECT_DOUBLE_EQ( sc.mw, mw );
   EXPECT_DOUBLE_EQ( sc.f_f0, f_f0 );
   EXPECT_DOUBLE_EQ( sc.vbar20, vbar );
   EXPECT_NEAR( sc.f, f, 1e-12 * f );
   EXPECT_NEAR( sc.D, D, 1e-12 * D );
   EXPECT_NEAR( sc.s, s, 1e-12 * s );
}
} // namespace

class US_ModelTest : public QtTestBase {
protected:
    void SetUp() override {
       ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
       model = std::make_unique<US_Model>();
    }

    void TearDown() override {
       model.reset();
       QtTestBase::TearDown();
    }

    std::unique_ptr<US_Model>     model;

    // Helper to create valid simulation component
    US_Model::SimulationComponent createValidComponent() {
        US_Model::SimulationComponent sc;
        sc.name = "Test Component";
        sc.mw = 50000.0;
        sc.s = 2.5e-13;
        sc.D = 1.0e-11;
        sc.f = 1.0;
        sc.f_f0 = 1.25;
        sc.vbar20 = 0.73;
        sc.signal_concentration = 1.0;
        return sc;
    }

    // Helper to create valid association
    US_Model::Association createValidAssociation() {
        US_Model::Association assoc;
        assoc.k_d = 1.0e-6;
        assoc.k_off = 1.0e-3;
        assoc.rcomps << 0 << 1;
        assoc.stoichs << 1 << -1;
        return assoc;
    }
};

// Constructor Tests
TEST_F(US_ModelTest, DefaultConstructor_InitializesCorrectly) {
EXPECT_FALSE(model->monteCarlo);
EXPECT_EQ(model->wavelength, 0.0);
EXPECT_EQ(model->variance, 0.0);
EXPECT_EQ(model->meniscus, 0.0);
EXPECT_EQ(model->bottom, 0.0);
EXPECT_EQ(model->alphaRP, 0.0);
EXPECT_EQ( model->subGrids, 1 );
EXPECT_THAT(model->description, QStringEq("New Model"));
EXPECT_EQ(model->optics, US_Model::ABSORBANCE);
EXPECT_EQ(model->analysis, US_Model::MANUAL);
EXPECT_EQ(model->global, US_Model::NONE);
EXPECT_EQ(model->nmcixs, 0);
EXPECT_EQ(model->coSedSolute, -1);
EXPECT_TRUE(model->modelGUID.isEmpty());
EXPECT_TRUE(model->editGUID.isEmpty());
EXPECT_TRUE(model->requestGUID.isEmpty());
EXPECT_TRUE(model->components.isEmpty());
EXPECT_TRUE(model->associations.isEmpty());
EXPECT_TRUE(model->dataDescrip.isEmpty());
EXPECT_TRUE(model->mcixmls.isEmpty());
}

// SimulationComponent Tests
TEST_F(US_ModelTest, SimulationComponent_DefaultConstructor) {
US_Model::SimulationComponent sc;

EXPECT_THAT(sc.name, QStringEq("New Component"));
EXPECT_TRUE(sc.analyteGUID.isEmpty());
EXPECT_EQ(sc.molar_concentration, 0.0);
EXPECT_EQ(sc.signal_concentration, 1.0);
EXPECT_EQ(sc.vbar20, TYPICAL_VBAR);
EXPECT_EQ(sc.mw, 50000.0);
EXPECT_EQ(sc.s, 0.0);
EXPECT_EQ(sc.D, 0.0);
EXPECT_EQ(sc.f, 1.0);
EXPECT_EQ(sc.f_f0, 1.25);
EXPECT_EQ(sc.extinction, 0.0);
EXPECT_EQ(sc.sigma, 0.0);
EXPECT_EQ(sc.delta, 0.0);
EXPECT_EQ(sc.oligomer, 1);
EXPECT_EQ(sc.shape, US_Model::SPHERE);
EXPECT_EQ(sc.axial_ratio, 10.0);
EXPECT_EQ(sc.analyte_type, 0);
EXPECT_TRUE(sc.c0.radius.isEmpty());
EXPECT_TRUE(sc.c0.concentration.isEmpty());
}

TEST_F(US_ModelTest, SimulationComponent_EqualityOperator_IdenticalComponents) {
US_Model::SimulationComponent sc1 = createValidComponent();
US_Model::SimulationComponent sc2 = sc1;

EXPECT_TRUE(sc1 == sc2);
EXPECT_FALSE(sc1 != sc2);
}

TEST_F(US_ModelTest, SimulationComponent_EqualityOperator_DifferentNames) {
US_Model::SimulationComponent sc1 = createValidComponent();
US_Model::SimulationComponent sc2 = sc1;
sc2.name = "Different Name";

EXPECT_FALSE(sc1 == sc2);
EXPECT_TRUE(sc1 != sc2);
}

// Association Tests
TEST_F(US_ModelTest, Association_DefaultConstructor) {
US_Model::Association assoc;

EXPECT_EQ(assoc.k_d, 0.0);
EXPECT_EQ(assoc.k_off, 0.0);
EXPECT_TRUE(assoc.rcomps.isEmpty());
EXPECT_TRUE(assoc.stoichs.isEmpty());
}

TEST_F(US_ModelTest, Association_EqualityOperator_IdenticalAssociations) {
US_Model::Association assoc1 = createValidAssociation();
US_Model::Association assoc2 = assoc1;

EXPECT_TRUE(assoc1 == assoc2);
EXPECT_FALSE(assoc1 != assoc2);
}

// Model Equality Tests
TEST_F(US_ModelTest, Model_EqualityOperator_IdenticalModels) {
US_Model model2;

EXPECT_TRUE(*model == model2);
EXPECT_FALSE(*model != model2);
}

TEST_F(US_ModelTest, Model_EqualityOperator_DifferentDescriptions) {
US_Model model2;
model2.description = "Different Description";

EXPECT_FALSE(*model == model2);
EXPECT_TRUE(*model != model2);
}

// Coefficient Calculation Tests
TEST_F(US_ModelTest, CalcCoefficients_ValidComponentWithSAndFf0_Success) {
US_Model::SimulationComponent sc = createValidComponent();
sc.s = 2.5e-13;
sc.f_f0 = 1.25;
sc.D = 0.0; // Will be calculated
sc.mw = 0.0; // Will be calculated

bool result = US_Model::calc_coefficients(sc);

EXPECT_TRUE(result);
// s and f/f0 are kept; mw, D and f satisfy the Svedberg and Stokes-Einstein equations and
// f is f/f0 times the friction of a sphere of that mass, which together fix them.
EXPECT_DOUBLE_EQ( sc.s, 2.5e-13 );
EXPECT_DOUBLE_EQ( sc.f_f0, 1.25 );
expectSvedbergRelation( sc );
expectStokesEinsteinRelation( sc );
const double f0 = sphereFriction( sc.mw, sc.vbar20 );
EXPECT_NEAR( sc.f / f0, 1.25, 1e-12 );
}

TEST_F(US_ModelTest, CalcCoefficients_InsufficientData_Failure) {
US_Model::SimulationComponent sc = createValidComponent();
sc.s = 0.0;
sc.D = 0.0;
sc.mw = 0.0;
sc.f = 0.0;
sc.f_f0 = 0.0;

bool result = US_Model::calc_coefficients(sc);

EXPECT_FALSE(result);
}

TEST_F(US_ModelTest, UpdateCoefficients_AllComponentsValid_Success) {
model->components << createValidComponent();
model->components << createValidComponent();
model->components[1].name = "Component 2";

bool result = model->update_coefficients();

EXPECT_TRUE(result);
}

TEST_F(US_ModelTest, UpdateCoefficients_EmptyComponents_Success) {
bool result = model->update_coefficients();

EXPECT_TRUE(result); // Should succeed with empty components
}

// Coefficient calculation edge cases

TEST_F(US_ModelTest, CalcCoefficients_ZeroMolecularWeight_ReportsFailure) {
US_Model::SimulationComponent sc = createValidComponent();
sc.mw = 0.0;
sc.s  = 0.0;
sc.D  = 0.0;
sc.f  = 0.0;

// A component with no mass has no derivable hydrodynamic coefficients.
EXPECT_FALSE(US_Model::calc_coefficients(sc));
}

TEST_F( US_ModelTest, CalcCoefficients_MwAndFf0_GiveTheSphereFrictionAndSvedbergCoefficients )
{
   US_Model::SimulationComponent sc = createValidComponent();
   sc.s                             = 0.0;
   sc.D                             = 0.0;
   sc.f                             = 0.0;

   ASSERT_TRUE( US_Model::calc_coefficients( sc ) );

   expectCoefficientsOfMwAndFf0( sc, 50000.0, 1.25, 0.73 );
   expectSvedbergRelation( sc );
}

TEST_F(US_ModelTest, CalcCoefficients_NonPositiveVbarFallsBackToTheTypicalValue) {
US_Model::SimulationComponent sc = createValidComponent();
sc.vbar20 = 0.0;
sc.s = 0.0;
sc.D = 0.0;
sc.f = 0.0;

ASSERT_TRUE(US_Model::calc_coefficients(sc));

// Nonpositive vbar20 falls back to TYPICAL_VBAR, and the coefficients use it.
expectCoefficientsOfMwAndFf0( sc, 50000.0, 1.25, TYPICAL_VBAR );
}

// Data description:  QXmlStreamWriter escapes attribute text once, so text with markup
// characters is written once-escaped and reads back as it was.
class US_ModelDataDescriptionTest : public US_ModelTest
{
   protected:
      QTemporaryDir dir;

      US_Model      modelWith( const QString& dataDescrip )
      {
         US_Model m;
         m.description = "description";
         m.modelGUID   = "11111111-1111-1111-1111-111111111111";
         m.dataDescrip = dataDescrip;
         m.components << createValidComponent();
         return m;
      }

      QByteArray fileText( const QString& path )
      {
         QFile file( path );
         return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray();
      }
};

TEST_F( US_ModelDataDescriptionTest, MarkupCharactersSurviveAFileRoundTrip )
{
   ASSERT_TRUE( dir.isValid() );
   const QString text  = "a<b> & \"c\" 'd' &lt;";
   US_Model      model = modelWith( text );
   const QString path  = dir.filePath( "m.xml" );
   ASSERT_EQ( model.write( path ), IUS_DB2::OK );

   US_Model loaded;
   ASSERT_EQ( loaded.load( path ), IUS_DB2::OK );
   EXPECT_THAT( loaded.dataDescrip, QStringEq( text ) );
}

TEST_F( US_ModelDataDescriptionTest, FileHoldsTheDescriptionEscapedOnce )
{
   ASSERT_TRUE( dir.isValid() );
   US_Model      model = modelWith( "a<b" );
   const QString path  = dir.filePath( "m.xml" );
   ASSERT_EQ( model.write( path ), IUS_DB2::OK );

   const QByteArray xml = fileText( path );
   EXPECT_TRUE( xml.contains( "dataDescrip=\"a&lt;b\"" ) ) << xml.constData();
}

TEST_F( US_ModelDataDescriptionTest, WritingLeavesTheDescriptionUnchanged )
{
   ASSERT_TRUE( dir.isValid() );
   const QString text  = "x > \"y\"";
   US_Model      model = modelWith( text );
   ASSERT_EQ( model.write( dir.filePath( "first.xml" ) ), IUS_DB2::OK );
   EXPECT_THAT( model.dataDescrip, QStringEq( text ) );

   // A second write of the same model gives the same file.
   ASSERT_EQ( model.write( dir.filePath( "second.xml" ) ), IUS_DB2::OK );
   EXPECT_EQ( fileText( dir.filePath( "first.xml" ) ), fileText( dir.filePath( "second.xml" ) ) );
}

TEST_F( US_ModelDataDescriptionTest, StoredEntityTextLoadsAsStored )
{
   // A file holding the escaped form of "a&lt;b" loads that text; reading does not decode
   // entities beyond the XML parser's own.
   const QString xml = "<?xml version=\"1.0\"?>\n<!DOCTYPE US_Model>\n<ModelData version=\"1.0\">"
                       "<model description=\"d\" modelGUID=\"11111111-1111-1111-1111-111111111111\" "
                       "dataDescrip=\"a&amp;lt;b\"/></ModelData>\n";
   US_Model      loaded;
   ASSERT_EQ( loaded.load_string( xml ), IUS_DB2::OK );
   EXPECT_THAT( loaded.dataDescrip, QStringEq( "a&lt;b" ) );
}

// A stray file such as Mbackup1.xml takes no part in the numbering: a model
// not on disk gets the next numbered name, and a stored model keeps its file
TEST( US_ModelFilename, AStrayFileIsNotNumbered )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString path  = dir.path();
   auto          write = [&path]( const QString& name, const QByteArray& bytes )
   {
      QFile file( path + "/" + name );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
      file.write( bytes );
   };
   write( "M0000001.xml", "<ModelData><model modelGUID=\"aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa\"/></ModelData>" );
   write( "Mbackup1.xml", "not a model" );

   bool newFile = false;
   EXPECT_EQ( US_Model::get_filename( path, "bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb", newFile ), path + "/M0000002.xml" );
   EXPECT_TRUE( newFile );

   EXPECT_EQ( US_Model::get_filename( path, "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa", newFile ), path + "/M0000001.xml" );
   EXPECT_FALSE( newFile );
}

// A model stored in a file whose name is not numbered keeps that file, and
// the file still takes no part in the numbering
TEST( US_ModelFilename, AGuidInAFileThatIsNotNumberedIsFound )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   const QString path  = dir.path();
   auto          write = [&path]( const QString& name, const QByteArray& bytes )
   {
      QFile file( path + "/" + name );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
      file.write( bytes );
   };
   write( "M0000001.xml", "<ModelData><model modelGUID=\"aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa\"/></ModelData>" );
   write( "Mabcdefg.xml", "<ModelData><model modelGUID=\"cccccccc-cccc-cccc-cccc-cccccccccccc\"/></ModelData>" );

   bool newFile = true;
   EXPECT_EQ( US_Model::get_filename( path, "cccccccc-cccc-cccc-cccc-cccccccccccc", newFile ), path + "/Mabcdefg.xml" );
   EXPECT_FALSE( newFile );

   EXPECT_EQ( US_Model::get_filename( path, "bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb", newFile ), path + "/M0000002.xml" );
   EXPECT_TRUE( newFile );
}
