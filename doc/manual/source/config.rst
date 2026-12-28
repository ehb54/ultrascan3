===========================================
UltraScan-III Configuration and Preference
===========================================


.. toctree:: 
  :maxdepth: 3

.. contents:: Index
  :local: 


Use this panel to choose folders, appearance, databases and instruments. Open it from the main UltraScan window with **Edit**, then **Preferences**.



.. image:: _static/images/screens/preferences.png
    :align: center

.. rst-class::
    :align: center

    **UltraScan-III Configuration**

UltraScan starts with default settings. Type a new value or choose the button beside it to browse. Choose **Save** to keep changes to the directories. The other settings on this panel are saved in their own windows, and the data location is saved as soon as you select it.

**Directories**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **WWW Browser**
    - The program that opens web pages. If it is in your search path, its name is enough, such as ``firefox``. Otherwise enter the full path.
  * - **Base Work Directory**
    - The main folder for your UltraScan files. **Save** creates this folder and the two below if they do not exist.
  * - **Imports Directory**
    - The folder for imported experimental data.
  * - **Temporary Directory**
    - The folder for temporary files.

**Miscellaneous Settings**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Default Data Location**
    - Where UltraScan loads and saves data unless you choose otherwise: **Database** or **Local Disk**.
  * - **Color Preferences**
    - Choose light or dark colors, or define your own. See :ref:`Color Configuration Panel <col-change>`.
  * - **Font Preferences**
    - Choose the font and size for all windows. See :ref:`Font Configuration Panel <fon-change>`.
  * - **Database Preferences**
    - Add your LIMS databases and choose the default. See :ref:`Database Configuration Panel <dat-change>`.
  * - **Master Password**
    - Set the password that protects your saved database passwords. Set it before adding a database. See :ref:`Master Password Panel <mp-change>`.
  * - **Advanced Settings**
    - Set debug output, the advanced level and the number of threads. See :ref:`Advanced Configuration Panel <adv-change>`.
  * - **Instrument Preferences**
    - Set up Optima instruments and record their calibrations. Available when the data location is **Database**. See :ref:`Instrument Preference Panel <opt-change>`.


.. _col-change:

Color Configuration Panel
=========================


.. image:: _static/images/screens/color-preferences.png
    :align: center

.. rst-class::
    :align: center

    **Color Configuration Panel**



The left side previews the colors. The right side changes them. You can also set the margin around plots.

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

The color scheme only decides which *defaults* are used. Every color you redefine below overrides the default in every scheme, so a screen element you have customized keeps its color when the desktop switches between light and dark. Setting an element back to its UltraScan default (select *UltraScan Default* in the scheme list and click *Set as Current*) makes it follow the light/dark switch again.

**Change a color**

1. Select an item under **Select a Screen Element**. Its colors appear under **Assign new Colors**.
2. Choose **Change** beside a color and pick a new one. The color chooser belongs to your operating system and may look different from the picture below.
3. Repeat for other colors and check the preview.
4. Choose **Set as Current** to use the colors in UltraScan. **Reset** returns to the colors in use.

.. image:: _static/images/color-2.png
    :align: center

.. rst-class::
    :align: center

    **Color Chooser**

**Save and reuse your colors**

- To save the colors shown, enter a name and choose **Save Color Scheme as**. Blanks are removed from the name.
- To use a saved scheme, select it under **Select Color Scheme**, then choose **Set as Current**.
- To delete a saved scheme, select it and choose **Delete**. **Current Scheme** and **UltraScan Default** cannot be deleted.


.. _fon-change:

Font Configuration Panel
========================



.. image:: _static/images/screens/font-preferences.png
    :align: center

.. rst-class::
    :align: center

    **Font Configuration**

1. Choose **Select Base Font** and pick a font and size. The font chooser belongs to your operating system and may look different from the picture below.
2. Check the samples. UltraScan uses slightly smaller and larger sizes of the same font in some places.
3. Choose **Save**. Windows that you open afterward use the new font.

**Select Default** returns to the standard font. Choose **Save** to keep it.

.. image:: _static/images/usfont-2.png
    :align: center

.. rst-class::
    :align: center

    **Font Chooser**


.. _dat-change:

Database Configuration Panel
============================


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
UltraScan program, however it was started. A program that is still open is
refused the next time it uses the database and asks you to sign in again,
with the master password or your server account password. If the server
cannot be reached, the launcher says that sign-out could not be confirmed;
the session then ends on the server once no program has used it for an hour.
Making another database the default is not a sign-out: programs that still
use the previous database keep its session.
A program in which you typed the master password and which has not used the
database yet is not reached by a sign-out in another program. It stays
unlocked until you close it.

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

.. image:: _static/images/screens/database-preferences.png
    :align: center

.. rst-class::
    :align: center

    **Database Configuration**


Your LIMS administrator can give you the connection details. You can save several databases. The one marked **(default)** is the one UltraScan uses.

**Add a database**

1. Choose **Reset** to clear the fields.
2. Fill in every field. If you copied a database address that starts with ``mysql://`` from your LIMS, choose **Paste** to fill in most of them, then enter what is missing.
3. Choose **Test Database Connectivity**. **Save Entry** becomes available when the connection succeeds.
4. Choose **Save Entry**. The first database you save becomes the default.

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Database Description**
    - Your own name for this database, shown in the list. Saving with a name that is already in the list replaces that entry.
  * - **User Name** and **DB Password**
    - The login for the database itself. Everyone at a facility usually shares it.
  * - **Database Name**
    - The name of the LIMS database, such as ``uslims3_Research``.
  * - **Host Address**
    - The address of the LIMS server.
  * - **Investigator Email** and **Investigator Password**
    - Your own LIMS login.

**Work with saved databases**

- To change the default, double-click a database in the list. UltraScan switches to it right away and marks it **(default)**.
- To edit an entry, double-click it, change the fields, test the connection and choose **Save Entry**. This also makes it the default.
- To remove an entry, double-click it, then choose **Delete Current Entry**. This removes it only from UltraScan on this computer. The database is not affected.


.. _mp-change:

Master Password Panel
=====================


.. image:: _static/images/screens/master-password.png
    :align: center

.. rst-class::
    :align: center
    
    **Change Master Password**

The master password encrypts the database passwords that UltraScan saves on this computer. UltraScan asks for it when it first needs one of them and remembers it only while UltraScan is in use.

1. Enter the old password. This field is not shown the first time.
2. Enter the new password in both fields.
3. Choose **Save**. Your saved database entries are encrypted again with the new password.

.. caution::
     The master password cannot be recovered. If you lose it, you have to enter your database logins again.


.. _adv-change:

Advanced Configuration Panel
============================


.. note:: 
    Some **UltraScan-III** applications output debug text to STDOUT or a log file. Some only include certain GUI elements when in an advanced mode. Certain applications can benefit from use of more than one thread. These variations are governed by the configuration values that are set in this panel. Actual values should be set only under the guidance of software developers, since meanings of settings vary considerably from application to application.

.. image:: _static/images/screens/advanced-settings.png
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
  * - **Noise Dialog Flag**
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

  * - **Save**
    - Save the settings on this panel.
  * - **Help**
    - Display this help.
  * - **Close**
    - Close this window. Changes that you have not saved are lost.


.. _opt-change:

Instrument Preference Panel
===========================


Use this panel to connect UltraScan to your Optima instruments. The instruments are stored in your default LIMS database, so everyone at your facility sees the same list. Only administrators can add, edit or delete one.

.. image:: _static/images/screens/instrument-list.png
    :align: center

.. rst-class::
    :align: center

    **Instrument Configuration**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Instrument List**
    - Select an instrument to see its settings below the list.
  * - **Add New Entry**
    - Set up another instrument.
  * - **Edit Current Entry**
    - Change the selected instrument, or record its calibration. See :ref:`Record a calibration <optima-calibration>`.
  * - **Delete Current Entry**
    - Delete the selected instrument. An instrument that experiments use cannot be deleted.
  * - **Test Connectivity**
    - Check that UltraScan can reach the selected instrument.

.. _instrument-entry:

**Add New Entry** and **Edit Current Entry** open this window. **Manage Calibrations** is available only for an instrument that is already saved.

.. image:: _static/images/screens/instrument-editor.png
    :align: center

.. rst-class::
    :align: center

    **Instrument Entry Dialog**

**Optima Host Connection Information**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Instrument Host Description**
    - The instrument's name. Always use the form “Optima” and a number, such as “Optima 1”.
  * - **Instrument Serial Number**
    - The instrument's serial number.
  * - **Instrument DB Host Address**
    - The network address of the Optima, usually a private address such as 192.168.1.10.
  * - **Instrument DB Port**
    - The port of the Optima's database, normally 5432.
  * - **Instrument Status Msg Port:**
    - The port that reports the instrument's status to UltraScan during a run. The connection is encrypted.
  * - **Instrument DB Name**
    - The name of the database on the Optima, normally ``AUC_DATA_DB``.
  * - **Instrument DB Username**
    - The login name for the Optima's database.
  * - **Instrument DB Password**
    - The password for that login.

**Chromatic Aberration Information**

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Radial Calibration Wavelength**
    - The wavelength at which the radial calibration was done, normally 250 nm.
  * - **Load Chromatic Aberration Array**
    - Load a file with one radial correction for each wavelength. See :ref:`Record a calibration <optima-calibration>` for the format.
  * - **Manage Calibrations**
    - See the calibration history, or record a calibration or an optical service.

**Installed Optical Systems**

For each of the three positions, choose the optical system that is installed, or **(not installed)**.

Choose **Save Entry** to save the instrument, or **Cancel** to discard your changes. Entries that you saved in **Manage Calibrations** are kept either way.

Ask your administrator for the connection settings.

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

   Each row of the file has the wavelength in nm and its offset in cm. This is
   the part around a 250 nm reference:

   .. code-block:: text

      249 -0.000010
      250 0
      251 0.000010

2. Choose **Manage Calibrations** below the load button, then **New Entry**.
   Under **Record**, select the loaded calibration or
   **Optical service**. Service ends coverage until the next dated calibration
   and requires no file.
3. Set **Effective Time (UTC)** to when the calibration or service took effect.
   The initial value is the current time. The line below the field shows the
   same moment in your local time, so you can check the conversion. Only UTC is
   recorded. Leave a profile undated if the actual time is unknown.
4. Select **Save**, check the instrument and time, then confirm with **Save**.
   Wait for **History saved**. Duplicate times for one instrument are rejected.
   Check the service record before retrying.

.. image:: _static/images/screens/calibration-entry.png
    :align: center

.. rst-class::
    :align: center

    **New Calibration Entry**

.. important::
   Saving here adds an entry immediately. Canceling the instrument edit cannot
   undo it. **Save Entry** alone does not give an undated profile an effective time.

   Until the first dated entry is recorded, exports use the instrument's undated
   profile. After that, runs from before the first entry export without
   correction. To keep correcting them, also record the earlier calibration with
   its actual time. Do this before loading a replacement if you have no copy of
   the earlier file.

.. _optima-calibration-history:

Inspect calibration history
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In **Manage Calibrations**, the newest entry appears first. **Scheduled**
entries take effect in the future. **Current** marks the latest entry in
effect at the time of the last refresh. If it is **Optical service**, no
calibration applies until the next dated calibration. Each **Past** entry
applied from its effective time up to the next entry.

.. image:: _static/images/screens/calibration-history.png
    :align: center

.. rst-class::
    :align: center

    **Calibration History**

Select a calibration and choose **View Profile** to inspect its reference and offsets in cm.
Enter a wavelength in **Go to Wavelength** to select its row. **Close** returns to the
history without replacing the loaded profile. Service entries have no offsets.

The list refreshes after a successful save. Choose **Refresh History** to
check for changes while the window is open. If history is unavailable, check
the database connection and ask the administrator to verify the calibration
procedures. An unavailable history does not mean the instrument has no entries.
If the LIMS does not support dated calibrations, **New Entry** is disabled and
exports use the instrument's undated profile until the LIMS is upgraded.

See :ref:`optima-export-calibration` for how these entries affect older runs.
