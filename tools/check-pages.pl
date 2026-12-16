#!/usr/bin/perl
#
# check-pages.pl: sanity checks for the User Advisory Panel pages.
#
# Run from the site's top folder:  perl tools/check-pages.pl
#
# Checks, for every *.html page in the top folder:
#  - the shared blocks (header, draft notice, footer) are identical in
#    every page, so an edit to one page was copied to the others;
#  - every local link, image and stylesheet points to a file that exists;
#  - no link starts with "/", which would break when the site is served
#    from a sub-path such as https://<owner>.github.io/<repo>/;
#  - opening and closing <div>, <ul>, <table> and <p> tags balance.
# It also lists placeholders left to fill in (FORM-URL).
#
# Exit status: 0 if all checks pass, 1 otherwise.

use strict;
use warnings;

my @pages = sort glob( "*.html" );
die "no *.html pages here; run from the site's top folder\n" if !@pages;

my @blocks = (
   [ 'BEGIN SHARED HEADER', 'END SHARED HEADER' ],
   [ 'BEGIN DRAFT NOTICE',  'END DRAFT NOTICE'  ],
   [ 'BEGIN SHARED FOOTER', 'END SHARED FOOTER' ],
);

my $errors = 0;
my %first;    # block name -> [ page, text ]

sub error { print "ERROR: @_\n"; $errors++; }

for my $page ( @pages ) {
   open( my $fh, '<', $page ) or die "cannot read $page: $!\n";
   my $html = do { local $/; <$fh> };
   close $fh;

   # Shared blocks must match the first page that has them.
   for my $b ( @blocks ) {
      my ( $begin, $end ) = @$b;
      if ( $html =~ /<!-- \Q$begin\E.*?-->(.*?)<!-- \Q$end\E/s ) {
         my $text = $1;
         if ( !$first{ $begin } ) {
            $first{ $begin } = [ $page, $text ];
         } elsif ( $first{ $begin }[1] ne $text ) {
            error( "$page: block '$begin' differs from $first{ $begin }[0]" );
         }
      } elsif ( $first{ $begin } || $page eq $pages[0] ) {
         # A block present in some pages must be present in all of them.
         error( "$page: block '$begin' missing" ) if $first{ $begin };
      }
   }

   # Strip comments before looking at links and tags.
   ( my $live = $html ) =~ s/<!--.*?-->//gs;

   while ( $live =~ /\b(?:href|src)\s*=\s*["']([^"']+)["']/g ) {
      my $url = $1;
      next if $url =~ m{^(?:https?:|mailto:|#)};
      if ( $url =~ m{^/} ) {
         error( "$page: root-relative link '$url' breaks under a sub-path" );
         next;
      }
      ( my $file = $url ) =~ s/[?#].*//;
      error( "$page: '$url' does not exist" ) if !-e $file;
   }

   for my $tag ( qw( div ul table p ) ) {
      my $open  = () = $live =~ /<$tag\b/gi;
      my $close = () = $live =~ /<\/$tag>/gi;
      error( "$page: $open <$tag> but $close </$tag>" ) if $open != $close;
   }

   my $todo = () = $html =~ /FORM-URL/g;
   print "note: $page: form link placeholder still present\n" if $todo;
}

# Stylesheets may refer to images too.
for my $css ( glob( "css/*.css" ) ) {
   open( my $fh, '<', $css ) or die "cannot read $css: $!\n";
   my $text = do { local $/; <$fh> };
   close $fh;
   while ( $text =~ /url\(\s*["']?([^"')]+)["']?\s*\)/g ) {
      my $url = $1;
      next if $url =~ m{^(?:https?:|data:)};
      my $file = "css/$url";
      error( "$css: '$url' does not exist" ) if !-e $file;
   }
}

print $errors ? "$errors error(s)\n" : "all checks passed (" . scalar( @pages ) . " pages)\n";
exit( $errors ? 1 : 0 );
