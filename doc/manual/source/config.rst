===========================================
UltraScan-III Configuration and Preference
===========================================


.. toctree:: 
  :maxdepth: 3

.. contents:: Index
  :local: 


There are a number of parameters that can be set to customize UltraScan-III according to personal preferences. The configuration panel is accessed from the main menu under the Edit menu: 



.. image:: _static/images/config.png
    :align: center

.. rst-class::
    :align: center

    **UltraScan-III Configuration**

If you start UltraScan-III for the first time, the configuration settings will be set to the UltraScan default settings. After starting the configuration panel, you can edit the items in the list or click on the respective pushbutton for the file selection window to select your preferred web browser or set data paths. When a path is required, select the desired directory name. For the browser, select a filename of a preferred browser. 

Configuration Functions
^^^^^^^^^^^^^^^^^^^^^^^

.. list-table::
  :widths: 20 50
  :header-rows: 0
  
  * - **WWW Browser:**
    - This is the path to the executable of your html browser. If your preferred browser (for example, firefox) is in your search path, the single word 'firefox' will suffice here, otherwise enter the complete path.
  * - **Base Work Directory:** 
    - The default location for all UltraScan related files and folders.
  * - **Import Directory:**  
    - The location where all data to be.
  * - **Temporary Directory**
    - The location where UltraScan stores temporary files.


**Miscellaneous Settings:**

.. list-table::
  :widths: 20 50
  :header-rows: 0        

  * - **Default Data Location**
    - The default location of the data storage and retrieval.         
  * - **Color Preferences:** 
    - See the Color Configuration below on the :ref:`Change <col-change>` button if you want to load or define a different color scheme.
  * - **Font Preferences:** 
    - See the Font Configuration below on the :ref:`Change <fon-change>` button if you want to set a new default font for all of UltraScan's applications. 
  * - **Database Preferences:** 
    - See the Database Configuration below on the :ref:`Change <dat-change>` button if you want to set the database username, password, database name and server host name.
  * - **Master Password:** 
    - See the Database Configuration below on the :ref:`Change <mp-change>` button to set or reset your personal **UltraScan-III** password. Be sure to remember the password. If it is lost, you will need to reset all saved database information in the *Database Preferences* panel.
  * - **Advanced Settings:** 
    - See the Database Configuration below on the :ref:`Change <adv-change>` button to set advanced settings related to debug, advanced level, and number of threads.

Once all settings are correct, click on **Save** to make your settings permanent.


Color Configuration Panel
=========================

.. _col-change:

.. image:: _static/images/color-1.png
    :align: center

.. rst-class::
    :align: center

    **Color Configuration Panel**



The color configuration control can be invoked from the configuration panel by clicking on the *Change* button from the color preferences option.

The panel has two sections, a *preview* section (on the left) and a *control* section (on the right). With this module you can select custom color combinations for all screen elements (widgets) used by UltraScan and save them as custom color schemes. You can also set the desired margin around graphs.

**Style** selects the Qt widget style. UltraScan uses *Fusion* by default, which is the only style that renders identically on Linux, Windows and macOS and that honors the UltraScan color settings on every platform.

**Color Scheme** selects which set of UltraScan default colors is used:

.. list-table::
  :widths: 25 75

  * - **Follow the desktop**
    - UltraScan uses its dark defaults when the desktop is set to a dark appearance and its light defaults otherwise, and switches over while the program is running. This is the default.
  * - **Light**
    - Always use the light defaults.
  * - **Dark**
    - Always use the dark defaults.

The color scheme only decides which *defaults* are used. Every color you redefine below overrides the default for both schemes, so a screen element you have customized keeps its color when the desktop switches between light and dark. Setting an element back to its UltraScan default (select *UltraScan Default* in the scheme list and click *Set as Current*) makes it follow the light/dark switch again.

To change a widget's color, select the widget you would like to change from the screen element listbox. All applicable colors for that widget will be shown in the Assign new Colors section. Click on the Change button for the desired color definition of the selected widget. A **Color Select** dialog will be displayed that lets you select and define custom colors for the selected color definition. After you click on the "OK" button you will be returned to the color configuration control window and the new color will be applied to the preview section of the screen. Continue to define new colors for each widget until all color changes you want to make have been applied.

.. image:: _static/images/color-2.png
    :align: center

.. rst-class::
    :align: center

    **Color Select Dialog**


To reset to the previous color definition, click on the *Reset* button. Click on *Set as Current* to apply the colors to the current scheme. If you want to save the scheme, define a name (without spaces) under Save Color Scheme as: and click on the Save Color Scheme as: button. Keep in mind that certain names are reserved for predefined UltraScan color schemes, and they cannot be overridden.

The number of colors that can be simultaneously displayed on the screen depends on your display adapter's memory and resolution. Common display settings are 16 bit (65536 colors), and 24 bit (~16.8 million colors).

If you want to delete a custom scheme, select the scheme and click on the Delete button. Predefined UltraScan schemes cannot be deleted. To select a different scheme from the list of available color schemes, simply double click on the desired scheme and click on the Save as Current button. 



Font Configuration Panel
========================

.. _fon-change:


.. image:: _static/images/usfont-1.png
    :align: center

.. rst-class::
    :align: center

    **Current Font Dialog**

Using this dialog, you can change the default font for all of UltraScan's applications. All fonts used in UltraScan are listed in this dialogue, and you should pick a font that displays well in the allotted space. When changing the font, a **Font Selection Dialog** will be displayed that lets you select and define custom fonts for UltraScan. After you click on the OK button you will be returned to the font configuration control window and the new font will be applied to the preview section of the screen.

Selecting *Save* will save the currently displayed font as the UltraScan *default* font.

.. image:: _static/images/usfont-2.png
    :align: center

.. rst-class::
    :align: center

    **Font Selection Dialog**


Database Configuration Panel
============================

.. _dat-change:

You can open Database Configuration before setting a master password. Choose how
each database profile signs in under **Sign in with**.

* **Use default** follows the configured security provider. With no setting,
  existing profiles use the master password. The environment variable
  ``US_SECURITY_PROVIDER`` overrides the profile for the running process.
  Remove a conflicting override before saving an explicit choice.
* **Master password** unlocks the saved database and investigator passwords.
  Set or change it in the Master Password panel.
* **Server account (PAM)** asks for the password of your account on the
  database server when you sign in. The server checks it through PAM, against
  a directory such as Active Directory or the server's own accounts. It is
  used once, to start your session, and is not saved anywhere: the program
  that asked keeps it in its own memory until the session has started, and
  can use it for at most 12 hours. After three wrong passwords the sign-in stops
  and the program says why; it also says why when the server cannot be
  reached. The server must have been upgraded to procedure-only access, and
  the computer needs the site's desktop account (see below).

Signing in starts a session on the server. The programs you open use it
without asking again, through a file that only your account can read. A
program that cannot use that file asks you itself and keeps its own session.
The session ends when you sign out, after an hour that no program uses it, or
at most 12 hours after sign-in (10 hours for a server account). When it has
ended, the next program asks you to sign in again; a program run without a
window stops and says so. On a server without session support, your programs
share the master password sign-in through the same file, for at most 12 hours
or until you sign out.

Administrators can require one method for this installation by setting
``requiredSecurityProvider`` in the native system-wide Qt settings for
``UltraScan3/UltraScan``. For example, ``directory`` requires a server account.
A conflicting profile, preference or environment override blocks sign-in.
Leave the key absent to allow normal profile selection. Server account policy
and database permissions must also be configured independently.

For server account sign-in, the administrator also sets ``desktopAccountUser``
and ``desktopAccountPassword`` in the same system-wide settings on each
computer: the database account every desktop at the site connects through
once you are signed in.
On a server upgraded to procedure-only access that account can only run
UltraScan's procedures, and each of them needs your session, so it gives no
access on its own.

Choose **File > Sign out** to end your session. It ends on the server and is
removed from the file your programs share, so it ends for every open
UltraScan program, however it was started. With the master password, sign-out
also locks every open program. A program that is still open is refused the
next time it uses the database and asks you to sign in again. If the server
cannot be reached, the launcher says that sign-out could not be confirmed;
the session then ends on the server once no program has used it for an hour.
Making another database the default is not a sign-out: programs that still
use the previous database keep its session.

Closing the launcher asks every program it started to close, so each can ask
to save your work, and signs out once they have all closed. If a program
stays open, the launcher stays open and signed in. Programs started outside
the launcher keep running and ask you to sign in again when they next use the
database.

.. _sign-off-password:

GMP forms that record a sign-off, such as the **GMP Run Submitter Form** and
the **GMP e-Signing Form**, ask for a comment and for your password every
time, even while you are signed in. The password field follows the sign-in
method of the default database profile. With the master password it is
**Your Password**, your own UltraScan password, or **Master Password** on a
server without session support. With a server account it is **Your Server
Account Password**. If the password is refused, the form says why and opens
again. After three refused passwords it closes without signing, and you can
start the action again.

    If UltraScan cannot create or attach to shared memory, it may stop before
    asking for your password. Other applications may be using all available
    shared memory slots. Save your work, quit other applications and retry
    the database action. If the error persists, restart your computer and
    open UltraScan first.

.. image:: _static/images/database.png
    :align: center

.. rst-class::
    :align: center

    **Database Configuration**


The database configuration panel allows you to configure the connection to the database that holds your experimental data. Here you can enter the name of the database, the username you use to connect to the database engine as well as your database login password, and finally the name of the host on which the database engine is running. UltraScan offers the option to configure multiple databases for facilities that may use multiple databases from different sites. The currently selected database is listed with the "(default)" tag. To change the default database, simply double-click on the desired database in the "Database List" section to select the database that needs to be set as default. Now click on the Save as Default button. The name in the database list with the "(default)" tag will then reflect the new default database.


When Reset is selected, the fields are cleared and a new entry can be entered. The Test DB Connectivity button will try to connect to the database in the Detailed Information fields to provide a confirmation that the data is correct.


To delete an entry, select it and click on Delete Current Entry. 


Master Password Panel
=====================

.. _mp-change:

.. image:: _static/images/master-pw.png
    :align: center

.. rst-class::
    :align: center
    
    **Change Master Password**

The user's master password needs to be entered in order to access encrypted database information. Enter the **old password** and the **new password** *twice* to change the password. When entering the password for the first time, the Old Password entry will not be shown.

.. caution::
     There is no way to recover the master password so it must be remembered. If the password is lost, UltraScan can be reset, but all database login settings will have to be manually reentered. 


Advanced Configuration Panel
============================

.. _adv-change:

.. note:: 
    Some **UltraScan-III** applications output debug text to STDOUT or a log file. Some only include certain GUI elements when in an advanced mode. Certain applications can benefit from use of more than one thread. These variations are governed by the configuration values that are set in this panel. Actual values should be set only under the guidance of software developers, since meanings of settings vary considerably from application to application.

.. image:: _static/images/advanced_config.png
    :align: center

.. rst-class::
    :align: center

    **Advanced Settings**

Adv. Config. Functions
----------------------

.. list-table::
  :widths: 20 50
  :header-rows: 0
  
  * - **Debug Text List**
    -  Additional debugging to aid in trouble-shooting can be turned on or off based on a debug text phrase. One or more of such phrases may be entered in this list. Leading or trailing blanks and multiple consecutive blanks are ignored. Entries entered here override any matching keys from installation defaults; prefix a key with ``-`` (e.g. ``-SimFloat``) to drop a default.
  * - **Installation Debug Defaults (Read-Only)**
    - Displayed when build-time, site-file, or environment debug text defaults are configured for the installation. These entries are read-only and are not copied into the user's saved settings.
  * - **Debug Level**
    - The quantity of debug outputs may be determined by the magnitude of the value selected here. The greater the count,the greater the number of debug lines output for applications that take advantage of the debug level value. 
  * -  **Advanced Level**
    - For certain applications, there are options that should only be visible and changeable by a highly knowledgeable user working in advanced mode. The level of advanced mode may be set with the counter here.
  * - **Number of Threads**
    - On multi-core computers, a thread count greater than one is advantageous in certain applications that are thread-aware. The number depends on the application and the available resources.
  * - **Noise Dialog Level**
    - This function enables user to select from multiple noise profiles that are associated with a model. When the level flag is 1 (enabled), in :doc:`Finite Element Viewer <fe_match/fe_match_main>`, user is prompted to select from a list of noise profiles, where the earlier profiles will have higher Model Sibling 000#. See :doc:`Finite Element Viewer <fe_match/fe_match_main>` help documentation for further instructions.
  * - **Reset to Last Saved** 
    -  All of the above settings can be made to revert to last-saved settings by clicking this button.

|

.. list-table:: **Debug Text Options**
    :widths: 20 50
    :header-rows: 1

    * - Debug Text Option
      - Description
    * - SetSpeedResolution
      - The resolution of the speed ``(raw_speed/speed_resolution)*speed_resolution``. Matched by the prefix ``SetSpeedReso`` (positive number for speed rounding; positive integer when writing TimeState files). Default: ``SetSpeedResolution=100``.
    * - SetSpeedLowAcc
      - The threshold for the acceleration rate to be considered low acceleration. Default: `SetSpeedLowAcc=250`
    * - SetSpeedLowR
      - The threshold for eligible experimental speed. Default: `SetSpeedLowR=1500`
    * - SpeedStepLowSec
      - Minimum time in seconds for a constant speed zone without scans to be treated as distinct speed step. Default: `SpeedStepLowSec=20`
    * - rmsCutoff
      - Scale-invariant raw-signal RMS cutoff for dropping solutes with negligible signal before NNLS in ``us_2dsa``, ``us_pcsa``, and ``us_mpi_analysis`` (case-insensitive key ``rmsCutoff=<value>``). Solutes with ``||a||_2 / sqrt(N) < rmsCutoff`` are excluded, where ``N`` is the total number of data points across all datasets in the solve (excluding Tikhonov rows), making the threshold independent of grid size ``N``. Default: ``rmsCutoff=0.005`` (0.5% of a unit-concentration plateau; matches legacy ``normCutoff=1.0`` at ``N = 40,000``). Set ``rmsCutoff=0`` or ``rmsCutoff=off`` (also ``false`` or ``no``) to disable raw-signal clipping. Read together with ``normCutoff``: the first valid entry in effective debug text (higher-precedence user or job entries first) decides, so ``rmsCutoff`` overrides an installation default ``normCutoff`` and vice versa.
    * - noiseCancelCutoff
      - Scale-invariant noise-cancellable energy cutoff (percentage, case-insensitive key ``noiseCancelCutoff=<value>``) applied when TI and/or RI noise is fitted (``noisflag != 0``) in ``us_2dsa``, ``us_pcsa``, and ``us_mpi_analysis``. Computes ``100 * (1 - ||P_perp a||_2^2 / ||a||_2^2)``, where ``P_perp`` projects out each dataset's fitted TI radial means and/or RI scan means across the data rows (independent of ``N``); solutes exceeding the threshold (``||P_perp a||_2^2 < ||a||_2^2 * (100 - noiseCancelCutoff) * 0.01``) are excluded as unidentifiable from noise. Default: ``noiseCancelCutoff=99.95`` (rejects solutes with less than ~2.24% visible RMS amplitude). Valid numeric values are ``> 0``; set ``noiseCancelCutoff=100`` (or ``>= 100``) or ``noiseCancelCutoff=off`` (also ``false`` or ``no``) to disable noise-cancellable clipping.
    * - normCutoff
      - Legacy ``N``-dependent raw L2-norm cutoff (``||a||_2 < normCutoff``, case-insensitive key ``normCutoff=<value>``; legacy default was ``1.0``) kept for backwards compatibility in ``us_2dsa``, ``us_pcsa``, and ``us_mpi_analysis``. Because ``||a||_2`` scales with ``sqrt(N)``, ``rmsCutoff`` (default ``0.005``) is used instead unless ``normCutoff=<value>`` is explicitly given before any ``rmsCutoff`` entry in effective debug text.
    * - 2dsaFinalNoiseOnly
      - Flag to apply any noise correction only on the final iteration.
    * - MC-GaussianSmooth
      - Flag to construct MC sigmas from residuals smoothed for each scan instead from iteration 1 residuals.
    * - 2dsaTiming
      - Flag to print debug timings in us_2dsa.
    * - protocolFromDisk
      - Flag to load protocols from disk and not from database.
    * - men2click
      - Flag to require user to specify right and left border of the meniscus in us_edit instead of specifying one position.
    * - pcsaTiming
      - Flag to print debug timings in us_pcsa.
    * - SimCache
      - ``SimCache=off`` (also ``0``, ``false``, or ``no``) turns off the cache of solute simulations in ``us_2dsa``, ``us_pcsa``, and ``us_mpi_analysis`` (on by default). ``SimCache`` and ``SimCacheMB`` are read together: the first of them in the effective debug text decides, so a user's or job's entry for either key overrides an installation default of the other. A user's or job's ``SimCache=on`` keeps the cache on against a default ``SimCache=off`` or ``SimCacheMB=0`` (with the default size, or a ``SimCacheMB`` size above 0).
    * - SimCacheMB
      - Memory cap of the solute simulation cache in MB (``0`` disables the cache). Applies to ``us_2dsa``, ``us_pcsa`` (default: 25% of available memory, from 256 MB to 4096 MB), and ``us_mpi_analysis``, where it is the size of the cache shared by the ranks of each node, for every method (default depends on the method and the job memory limit, and is bounded by the host's ``US3_SIM_CACHE_MB``). When shared memory is too small for a GA's cache, each rank keeps its own cache of the node's size divided by its ranks.
    * - SimCachePolicy
      - ``SimCachePolicy=first`` or ``SimCachePolicy=recent`` overrides what the ``us_mpi_analysis`` simulation cache keeps when full, for the node-shared cache and a GA's fallback cache in each rank (default: ``recent`` for GA, DMGA, and multi-master-group jobs; ``first`` otherwise).
    * - SimFloat
      - `SimFloat=on` rounds the solute simulations of us_2dsa and us_pcsa fits to float precision, and the simulation cache stores them as floats (half the cache memory). Results differ slightly from the default double-precision fit. In us_mpi_analysis (job `debug_text`) the simulations are rounded as well, and its simulation caches (the node's shared cache and the per-rank caches, e.g. of the GA) keep them as floats; the node's cache report then says "readings stored as floats". A band-forming fit (with thresholds) keeps the simulations it uses in double; only its cache holds floats. Off by default.
    * - SimFloatNNLS
      - `SimFloatNNLS=on` builds the A matrix and data vector of the us_2dsa, us_pcsa and us_mpi_analysis fits in float precision and solves the NNLS (with any TI/RI noise) in float precision, halving the memory of the A matrix, the largest memory use of a fit. Sums and products are computed in double; the fitted noise, residuals and variance are computed in double. Results differ slightly from the default double-precision fit. Rarely, a solute of negligible concentration is kept or dropped, and on fine grids (e.g. 192 x 192) a solute can move to a neighbouring grid point, with little change of the mean s and f/f0 and of the RMSD. Independent of `SimFloat`. The fast normal-equation path of us_mpi_analysis (few solutes, no noise) stays in double. Off by default.
    * - 2DSA-OrderedMerge
      - Flag to investigate the merging of 2DSA subgrid results in ``us_2dsa`` and ``us_mpi_analysis``: wait until all tasks of a depth are complete, then pool their results in task (subgrid) order. Each pool holds at least two results and is closed when the next result would exceed the merge limit, so fits do not depend on thread or worker timing. Off by default (``us_2dsa`` merges results as threads finish; ``us_mpi_analysis`` merges them in queue order as they become ready).
    * - 2DSA-MergePool
      - ``2DSA-MergePool=N`` uses ``N`` as the maximum number of solutes in a 2DSA merge task in ``us_2dsa`` and ``us_mpi_analysis`` instead of the limit derived from the subgrid size (with either merge mode). Default: the subgrid-derived limit.
    * - MinThreadComponents
      - Minimum components per thread before multi-threaded ASTFEM simulation is used. Default: ``MinThreadComponents=25``.
    * - g_redo_inc
      - Positive integer generation interval for rebuilding the DMGA search grid in ``us_mpi_analysis``. Default: ``g_redo_inc=10``.
    * - base_sig
      - Base mutation sigma for DMGA workers in ``us_mpi_analysis``. Default: ``base_sig=0.2``.
    * - ksame_base
      - Base generation count for DMGA early termination in ``us_mpi_analysis`` (clamped to at least 2). Default: ``ksame_base=6``.
    * - ksame_step
      - Step size scaling DMGA early-termination patience with the number of floating parameters in ``us_mpi_analysis`` (clamped to at least 1). Default: ``ksame_step=3``.
    * - DB_ENFORCE_DEFAULT_SSL_SECURITY
      - Flag to enforce the use of the OS configured default SSL security level for database connections, instead of lowering it to zero for UltraScan database connections.
    * - auto_positioning
      - ``auto_positioning=true`` enables the legacy window positioning behavior on Linux and macOS instead of relying on the OS window manager (must include ``=true``, not a bare flag; ignored on Windows).
    * - ga_normal
      - ``ga_normal=1`` computes GA fitness in ``us_mpi_analysis`` from the normal equations (Cholesky + NNLS on the Gram matrix) when eligible instead of QR. Default: ``ga_normal=0``.
    * - ga_normal_check
      - ``ga_normal_check=1`` compares normal-equation GA fitness against the QR path on every gene in ``us_mpi_analysis`` and logs the maximum difference. Default: ``ga_normal_check=0``.
    * - bucket_soft
      - GA soft-bucket mode in ``us_mpi_analysis``: ``0`` hard buckets (default), ``1`` soft walls (no penalty inside the bucket, quadratic outside), ``2`` Gaussian prior around the bucket centre.
    * - bucket_lambda
      - Penalty weight for GA soft buckets in ``us_mpi_analysis``. Default: ``bucket_lambda=1.0``.
    * - bucket_margin
      - Maximum extension outside each GA bucket in bucket widths when ``bucket_soft`` is non-zero in ``us_mpi_analysis``. Default: ``bucket_margin=0.5``.
    * - s_step, k_step
      - Absolute GA grid step in ``s`` and ``f/f0`` in ``us_mpi_analysis`` (``> 0`` replaces ``s_grid`` / ``k_grid``). Default: ``0`` (use ``s_grid`` / ``k_grid``).
    * - early_stop
      - GA early termination in ``us_mpi_analysis`` (``1`` enabled [default], ``0`` run all generations).
    * - SimCacheLimitMB, SimCacheStress, NodeSplit, fail_load_rank
      - Internal ``us_mpi_analysis`` regression-test hooks (override memory limit in MB, stress-empty the simulation cache, split ranks into pseudo-nodes, or force a data load failure on a specific rank). Ignored in installation defaults.

**Installation Debug Text Defaults**

Site administrators can configure default debug text entries for an installation (for example, enabling ``SimFloat=on,SimFloatNNLS=on`` by default on an HPC cluster or shared desktop installation) while allowing users and jobs to override them. Precedence from lowest to highest:

1. **Built-in defaults** in the program code.
2. **Build-time defaults**: set ``-DUS3_DEFAULT_DEBUG_TEXT="SimFloat=on,SimFloatNNLS=on"`` with CMake (or ``--default-debug-text`` / ``US3_DEFAULT_DEBUG_TEXT`` with ``scripts/build.sh`` and ``scripts/build.ps1``; in qmake, set ``US3_DEFAULT_DEBUG_TEXT`` in ``local.pri`` using comma-separated ``key=value`` entries without spaces, as qmake splits whitespace into separate ``DEFINES``).
3. **Site defaults file**: ``<install_dir>/etc/us3_debug_defaults`` (or the path in ``US3_DEBUG_DEFAULTS_FILE``), with one entry per line (comma-separated entries on a line are also accepted; ``#`` starts a comment).
4. **Environment defaults**: comma-separated entries in ``US3_DEBUG_DEFAULTS``.
5. **User / job debug text**: entries in this panel (desktop applications) or the job XML ``debug_text`` parameter (``us_mpi_analysis``).

User or job entries always take precedence over matching keys (case-insensitive) from lower layers. Overriding is per key; of the related keys, ``SimCache`` and ``SimCacheMB`` are read together, so a job's ``SimCacheMB=64`` also overrides an installation default ``SimCache=off``. To disable a default option that has an explicit value, set the overriding value (e.g. ``SimFloat=off``). To remove any default flag or option completely so the built-in default applies, prefix the key with ``-`` (e.g. ``-SimFloat`` or ``-2dsaTiming``). Internal test hooks (``fail_load_rank``, ``NodeSplit``, ``SimCacheStress``, ``SimCacheLimitMB``) are ignored if placed in installation defaults.

In ``us_mpi_analysis``, rank 0 reads the site defaults file and environment defaults and broadcasts them to all MPI ranks so every node runs with identical settings, then logs the effective debug text and the origin of each entry. Invalid values in installation default layers emit a warning citing their origin and fall back to the built-in default so a misconfigured default does not abort jobs, whereas invalid GA option values in a job's own ``debug_text`` abort the job. On the desktop, any active installation defaults are displayed as read-only in this panel and are not copied into the user's saved settings.

|

.. list-table:: **Window Controls**
  :widths: 20 50
  :header-rows: 0 

  * - **Reset** 
    - Indicate that parameters are to be reset and the plots re-displayed based on original parameters.
  * - **Help** 
    - Display this detailed help.
  * - **Close** 
    - Close all windows and exit.


Instrument Preference Panel
===================================

.. _opt-change:

.. note:: 
    Whenever UltraScan needs to use an Optima host entry, it needs the user's master password. The first time it is needed, it will prompt for it and save it in memory, but not on disk storage. When needed again, UltraScan uses the stored password. Before this can be done, the master password needs to be set up and a cryptographic hash of the password stored. Use the :ref:`Master Password <mp-change>` panel, accessed from the main configuration panel, to set up or change the master password. 

.. image:: _static/images/optima_host_config.png
    :align: center

.. rst-class::
    :align: center

    **Instrument Configuration**

The Optima host configuration panel allows you to configure the connection to one or more Optima instruments in your lab. Here you can enter the description, host address and port of the Optima instrument, as well as Optima database name, user name, and password. Additional information includes a radial calibration wavelength, a file from which to upload a chromatic aberration array, and installed optical systems.

When Add *New Entry* or *Edit Current Entry* is selected, one of the following dialogs is opened: 

.. image:: _static/images/optima_config_new.png
    :align: center

.. rst-class::
    :align: center

    **New Entry Dialog**

**Optima Host Connection Information**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Instrument Host Description**
    - An Optima host description, always given in a strict “Optima (number)” form, such as “Optima 1”.
  * - **Instrument Serial Number**
    - The instrument's serial number.
  * - **Instrument DB Host Address**
    - IP address to the Optima, generally in a non-routable subnet (example: 192.168.*.*).
  * - **Instrument DB Port**
    - Port to the Optima database.
  * - **Instrument Status Msg Port:**
    - Port used for the UltraScan data acquisition software (ssl-encrypted data exchange)
  * - **Instrument DB Name**
    - Name of the database on the Optima AUC system.
  * - **Instrument DB Username**
    - Optima database login name.
  * - **Instrument DB Password**
    - Optima database login password.

**Chromatic Aberration Information**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Radial Calibration Wavelength**
    -  Wavelength at which radial calibration was performed. 
  * - **(Load) Chromatic Aberration Array**
    -  A file (specified in a file dialog) containing an array of wavelength/value pairs that specify radial position corrections for each wavelength.
  * - **Save Entry**  
    -  Update instrument settings in the database.
  * - **Cancel**
    -  Discard unsaved instrument edits. Entries saved in **Manage Calibrations** remain in the database.
  * - **Installed Optical Systems**
    - Up to three optical systems available on the instrument where choices are: 
  * - * UV/Visible
      * Rayleigh interference
      * (not installed) - Available optical slot
    -

**Installed Optical Systems**: 
Text description of which optical system is installed (UV/Visible, Rayleigh interference or available slot)

Test the connection to the new or modified instrument by clicking *Test Connectivity*


For appropriate Optima Host values, consult with your administrator or with the authors of this software.

.. note::
    To delete an entry, select it and click on Delete Current Entry.

.. _optima-calibration:

Record a calibration or optical service
---------------------------------------

In database mode, choose **Change** beside **Instrument Preferences**.
Select a saved Optima and choose **Edit Current Entry**. You need instrument
editing privileges. For a new instrument, save it first and reopen it for editing.

1. For a calibration, set **Radial Calibration Wavelength** and choose
   **Load Chromatic Aberration Array**. Supply one finite offset in cm for
   each whole wavelength from 190 through 800 nm, in ascending order (611 rows).
   If validation fails, the previous profile stays loaded. For an existing
   undated profile, verify the profile and reference before assigning a date.
2. Choose **Manage Calibrations** below the load button, then **New Entry**.
   Under **Record**, select the loaded calibration or
   **Optical service**. Service ends coverage until the next dated calibration
   and requires no file.
3. Set **Effective Time (UTC)** to when the calibration or service took effect.
   The initial value is the current time. Convert local records to UTC and
   leave a profile undated if the actual time is unknown.
4. Select **Save**, check the instrument and time, then confirm with **Save**.
   Wait for **History saved**. Duplicate times for one instrument are rejected.
   Check the service record before retrying.

.. important::
   Saving here adds an entry immediately. Canceling the instrument edit cannot
   undo it. **Save Entry** alone does not give an undated profile an effective time.

Inspect calibration history
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In **Manage Calibrations**, the newest entry appears first. **Scheduled**
entries take effect in the future. **Current** marks the latest entry in
effect at the time of the last refresh. If it is **Optical service**, no
calibration applies until the next dated calibration. Each **Past** entry
applied from its effective time up to the next entry.

Select a calibration and choose **View Profile** to inspect its reference and offsets in cm.
Enter a wavelength in **Go to Wavelength** to select its row. **Close** returns to the
history without replacing the loaded profile. Service entries have no offsets.

The list refreshes after a successful save. Choose **Refresh History** to
check for changes while the window is open. If history is unavailable, check
the database connection and ask the administrator to verify the calibration
procedures. An unavailable history does not mean the instrument has no entries.

See :ref:`optima-export-calibration` for how these entries affect older runs.
