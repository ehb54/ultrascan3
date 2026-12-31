=======================================
Enter New Analyte Tab
=======================================

.. toctree:: 
  :maxdepth: 3

.. contents:: Index
  :local: 


**Panel Tab Options:**

* :doc:`Select Analyte <analyte_select>` - A panel whose primary purpose is to select an analyte to return to the caller.
* :ref:`Enter New Analyte <analyte_new>` - A panel whose primary purpose is to enter a brand new analyte, defined by specifying sequence for protein and nucleic components or manually enter the molecular weight (Da), Vbar and other required parameters of proteins, RNA, DNA, Carbohydrate/other analytes. 
* :doc:`Edit Existing Analyte <analyte_edit>` - A panel whose primary purpose is to add spectral characteristics of an already existing analyte.
* :doc:`Analyte Settings <analyte_settings>` - A panel whose primary purpose is to set Database-or-Disk input, the investigator; or to synchronize the local analyte components file from the database.

Enter New Analyte Panel
==========================

.. _analyte_new: 

Using this panel, the user can create a new analyte in the current database or in the local disk. A new analyte can be entered by clicking the :ref:`Enter Sequence <analyte_sequence>` and pasting the sequence.  The MW, Vbar and E280 (for Proteins) will be automatically updated once the sequence is saved. 

.. image:: ../_static/images/analyte_newp.png
    :align: center

.. rst-class:: 
    :align: center

    **Add Analyte Window - Protein View**

|

.. image:: ../_static/images/analyte_newd.png
    :align: center

.. rst-class:: 
    :align: center    

    **Add Analyte Window - DNA/RNA View**

The RNA calculation counts 306.168 Da per uridine, including those on a
complementary strand. Moving a single terminal phosphate between the 3′
and 5′ ends leaves the molecular weight unchanged for both DNA and RNA.

When you reopen an older analyte, the calculated mass may increase by
15.999 Da per RNA uridine and 0.10 Da per strand with a 3′ phosphate.
Review the recalculated mass before saving. Check any molecular weights
previously copied into model components separately.

|

.. image:: ../_static/images/analyte_newc.png
    :align: center

.. rst-class:: 
    :align: center

    **Add Analyte Window - Carbohydrate/Other View**

|

.. _analyte_sequence:

.. image:: ../_static/images/analyte_new_sequence.png 
    :align: center

.. rst-class:: 
    :align: center

    **Add Analyte Sequence Window**

.. _add-analyte-spectrum:

Add Analyte Spectrum 
========================

The panel can also add a spectrum of the analyte by clicking and opening the :ref:`Manage Spectrum menu <analyte_spec>` and manually entering the extinction coefficient at a specified wavelength (**Enter Manually**), by loading a csv file from local disk (**Upload from disk**), or by loading a dilution spectrum series and fitting to determine the extinction coefficient in the :ref:`Analyte Spectrum Fitter <analyte_spec_fitter>` module. 

.. _analyte_spec: 

.. image:: ../_static/images/analyte_specmenu.png
    :align: center

.. rst-class:: 
    :align: center

    **Select Analyte Window - Protein View**

|

.. _analyte_spec_fitter: 

.. image:: ../_static/images/analyte_spec-gui.png
    :align: center

.. rst-class:: 
    :align: center
    
    **Select Analyte Window - Protein View**
