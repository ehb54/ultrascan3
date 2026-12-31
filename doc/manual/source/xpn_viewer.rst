====================================
Beckman Optima Data Viewer
====================================


.. toctree:: 
  :maxdepth: 3

.. contents:: Index
  :local: 


The **Load Raw Optima Data** allows the user to visualize and load raw data collected from connected Optima instruments via Data Acquisition or GMP modules and export as OpenAUC format. This module functions during and after data collection.

.. image:: _static/images/xpn_viewer.png

.. rst-class::
    :align: center

    **Beckman Optima Data Viewer**


.. image:: _static/images/xpn_viewer-loaded.png

.. rst-class::
    :align: center

    **Loaded Data Viewer**

Data Viewer Process:
=====================

  1. Ensure the instrument is connected by reading a green **connected** text in the **Connection Status:** textbox. 
  2. Select the instrument from the **DB Host** pulldown menu. 
  3. Click **Load Raw Optima Data** for raw Optima data or **Load US3 AUC Data** to call a previously imported dataset.

.. image:: _static/images/xpn_viewer-saved.png 
  :align: center

.. rst-class::
    :align: center

    **Saved Data**
    
Data Viewer Functions:
========================

Load the Run
-------------

.. list-table::
  :widths: 20 50
  :header-rows: 0
  
  * - **Directory Text Box**
    - The location of the directory file the scans will be saved in. 
  * - **DB Host**
    - Name of the Optima instrument.
  * - **Connection Status:**
    - Status of connection to Optima instrument(s).
  * - **Run ID:**
    - Name of the data run id. 
  * - **Load Raw Optima Data:**
    - open the Raw Optima PostgrSQL database runs to load a run. 
  * - **Load US3 AUC Data**
    - Load local disk US3 files using **US3 Directories with Optima-derived .auc Files** dialog. 
  * - **Reset Data**
    - Reset module and remove loaded data. 
  * - **Data Details**
    - This button brings up a report file :ref:`Optima Raw Data Statistics <data_details>` to  that describes additional information associated with the data.
  * - **Refresh Plot**
    - Refreshes the Plot settings to default. 
  * - **Export OpenAUC**
    - Exports .auc files to the directory location. For data loaded with **Load US3 AUC Data**, this overwrites the .auc files that were loaded. An existing time state file is kept. If the run ID was changed, the files go to the directory of the new run ID, and the time state is copied there, replacing one that is already there. The question before the export names the directory. An export with an empty run ID is refused. A file that was loaded is only written again from its own data. When several loaded files would be written under one file name, such as a file and a copy of it, or a loaded file would be written under the name of another loaded file, only the file that was loaded under that name is written and the others are reported; when none of them was loaded under that name, none is written. File names that differ only in upper and lower case count as one name. When no file is written, no directory is created and the run ID and directory shown stay as they were. The radii are not corrected for chromatic aberration again. 
  * - **Update Data**
    - Scans the connected instrument for updated data. 
  * - **Auto Update**
    - Set the module to automatically Update. 
  * - **Update Interval Seconds:** 
    - Set the time interval of the update. 

Plot Controls: 
---------------

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Radius Start:**
    - Start of data range. 
  * - **Radius End:**
    - End of data range.
  * - **Optical Systems:**
    - Select the type of data collected.  
  * - **Cell/Channel:**
    - Name of cell and channel. 
  * - **Lambda Range:**
    - Wavelength range of the data collected.  
  * - **Plot Triple:**
    - Select the Triple to plot. 
  * - **Color Map**
    - Load a color map generated to change the default color schema. 


Scan Controls
----------------

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **From:** 
    - Start of scans
  * - **To:**
    - End of scans
  * - **Exclude Scan Range:**
    - Set range of scans to exclude. 
  * - **Include All scans**
    - Include all excluded scans. 

Status
--------

.. list-table::
  :widths: 20 50
  :header-rows: 0

  * - **Description textbox**
    - Module action status box. 
  * - **Help**
    - The Help Documentation of this module.  
  * - **Close**
    - Close window. 

.. _data_details:


.. grid:: 2
  :gutter: 2 

  .. grid-item:: 

    .. image:: _static/images/xpn_report1.png
      :align: left
      :width: 100%

  .. grid-item:: 

    .. image:: _static/images/xpn_report2.png
      :width: 100%
      :align: right

.. rst-class:: center

    **Data Details**

.. _optima-export-calibration:

Chromatic correction during export
===================================

For raw Optima data, **Export OpenAUC** uses the latest entry for that
instrument at or before the original run start. When prompted, choose **Yes**
to apply the displayed calibration or **No** to keep the measured radii.
Each export starts from the raw measurements. A zero offset leaves the radius
unchanged. Interference data, wavelength scan axes and reopened AUC files
receive no additional correction.

A missing start time, a run before the first calibration or an optical service
gap leaves the radii unchanged. A valid profile with all zero offsets still
counts as a match.

An instrument without any dated entry, or on a LIMS that does not support
dated calibrations, has one undated profile. Export then says so and offers
that profile. It is the profile stored now, so it may not match the
calibration in effect when an older run was made. After the first dated entry
is recorded, the undated profile is no longer used for that instrument.
See :ref:`optima-calibration` to record a known calibration time.
