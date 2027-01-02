"""Sections for the MPC's numeric parameter list."""

GROUPS = ('Main', 'Osc', 'Env', 'Filter', 'LFO', 'Matrix', 'Arp', 'FX',
          'Settings', 'Presets', 'Editor')
LABEL_PREFIXES = {'Osc', 'Env', 'Filter', 'LFO', 'Arp', 'FX'}
BROWSER_CURRENT_CATEGORIES = 'visual.browserCurrentCategories'
BROWSER_CATEGORY_PICKER = (
    ('ui.presets.categoryCursor', 'Category Cursor', 'int', 49),
    ('ui.presets.categoryScroll', 'Category Scroll', 'float', 1),
    ('ui.presets.categoryConfirm', 'Confirm Category', 'bool', 1),
    ('ui.presets.categorySelect', 'Select Visible Category', 'int', 7),
    ('visual.browserCategoryCursorRow', 'Highlighted Category Row', 'int', 7),
    *((f'visual.browserCategoryRow.{row}', f'Category Row {row+1}', 'int', 1048575) for row in range(7)),
    *((f'visual.browserCategoryChecked.{row}', f'Category Row {row+1} Selected', 'bool', 1) for row in range(7)),
)
CATEGORY_PICKER_SLOTS = {identity:slot for slot,(identity,*_) in enumerate(BROWSER_CATEGORY_PICKER)}
SETTINGS_CATEGORY_LIST_SLOTS = {'ui.presetCategories.'+field for field in
                               ('cursor','scroll','selectionRow','confirm','count')}
SOFT_DESTINATION_NAVIGATION_SLOTS = {'ui.softDestinationPicker.'+field for field in ('cursor','confirm','count')}
FILTER_ENVELOPE_AMOUNT_CONTROLS = tuple(f'ui.filter{number}.envelopeAmount' for number in (1,2))
MOD_ENVELOPE_SLOPES = ('modEnvelope0.slope','modEnvelope1.slope')
ENVELOPE_SLOPES = {'amplitude': 'ti2Amplitude3', 'filterEnvelope': 'filterEnvelopeSlope',
                   **{key.split('.')[0]: key for key in MOD_ENVELOPE_SLOPES}}
ENVELOPE_FADE_LEVELS = tuple(f'visual.envelope.{prefix}.fade' for prefix in ENVELOPE_SLOPES)
ENVELOPE_ATTACK_PATHS = ('mask', 'strokeFirst', 'strokeSecond')
ENVELOPE_FADE_PATHS = ('fadeLeftFirst', 'fadeLeftSecond', 'fadeRightFirst', 'fadeRightSecond')
ENVELOPE_PLOT_PATHS = ENVELOPE_ATTACK_PATHS + ENVELOPE_FADE_PATHS
ENVELOPE_PLOT_VIEWS = (
    *((prefix, 'summary', 280, 70, 1, 2) for prefix in ('amplitude', 'filterEnvelope')),
    *((prefix, 'detail', 1204, 112, 24, 5) for prefix in ENVELOPE_SLOPES),
)
MATRIX_CLEAR_CONTROLS = ('ui.tiMatrix.clearCommand', 'ui.tiMatrix.clearPending')


def envelope_plot_key(prefix, view, path):
    return f'visual.envelope.{prefix}.{view}.plot.{path}'


def host_name(parameter):
    identity = parameter['id']
    if identity in ('ui.qlink.8', 'ui.qlink.9', 'ui.qlink.10'):
        return f'Soft Knob {int(identity.rsplit(".", 1)[1]) - 7}'
    return parameter.get('hostName', parameter['name'])


def group(parameter):
    identity = parameter['id']
    # A graph carrier may mention its filter or LFO in its diagnostic name.
    if identity.startswith('visual.'):
        return 'Editor'
    prefix = host_name(parameter).partition(' ')[0]
    if prefix in LABEL_PREFIXES:
        return prefix
    if identity.startswith(('matrix', 'tiModulation.slot', 'ui.matrix.', 'ui.tiMatrix.', 'ui.modulation.')):
        return 'Matrix'
    if identity.startswith(('lfo', 'tiModulation.lfo', 'ui.lfo')):
        return 'LFO'
    if identity.startswith(('browser.', 'ui.presets.', 'ui.choice.browser.')):
        return 'Presets'
    main_controls = ('gain', 'pan', 'project.masterVolume', 'ui.qlink.8', 'ui.qlink.9', 'ui.qlink.10')
    if identity in main_controls or identity.startswith(('macro.', 'tiModulation.soft')):
        return 'Main'
    if identity == 'keyMode' or identity.startswith(('project.', 'tiModulation.bend', 'ui.voice.')):
        return 'Settings'
    return 'Editor'


def sort_key(index, parameters):
    parameter = parameters[index]
    # Keep editor-only additions after the previously published host slots.
    identity = parameter['id']
    if identity in CATEGORY_PICKER_SLOTS:
        # The virtual list takes the old category grid's read-only view slots.
        slot=CATEGORY_PICKER_SLOTS[identity]+1
        return 3, GROUPS.index('Editor'), True, f'preset category {slot:02d} selected', index
    appended = 1 if identity.startswith('visual.browserRowCategory.') else 0
    if identity in ('browser.favoritesFilter', 'visual.browserFavorite'):
        appended = 2
    if identity.startswith('visual.browserCategorySelected.'):
        appended = 3
    if identity in ('browser.cursor','browser.confirm','browser.drag','visual.browserSelectionRow') or identity.startswith('browser.select.'):
        appended = 4
    if identity in ('ui.softKnob.nameCommand', 'ui.softKnob.nameDraft'):
        appended = 5
    if identity.startswith('ui.presetCategories.'):
        appended = 6
    if identity.startswith('ui.softDestinationPicker.'):
        appended = 7
    if identity.startswith('visual.eq.'):
        appended = 8
    if identity in ('browser.previous', 'browser.next'):
        appended = 9
    if identity == 'visual.settings.view':
        appended = 10
    if identity in ('visual.filter0.response','visual.filter1.response'):
        appended = 11
    if identity in ('effects.eqLowEnabled','effects.eqMidEnabled','effects.eqHighEnabled'):
        # Keep the existing knob/Q-Link assignments when adding band switches.
        appended = 12
    if identity in SETTINGS_CATEGORY_LIST_SLOTS:
        appended = 13
    if identity in SOFT_DESTINATION_NAVIGATION_SLOTS:
        appended = 14
    if identity == BROWSER_CURRENT_CATEGORIES:
        appended = 15
    if identity in FILTER_ENVELOPE_AMOUNT_CONTROLS:
        appended = 16
    if identity in MOD_ENVELOPE_SLOPES:
        appended = 17
    if identity in MATRIX_CLEAR_CONTROLS:
        appended = 18
    if identity in ENVELOPE_FADE_LEVELS:
        appended = 19
    if identity.startswith('visual.eqPath.'):
        appended = 20
    if identity.startswith('visual.envelope.') and '.plot.' in identity:
        # Append the envelope paths after the established oscillator and filter carriers.
        return 21, GROUPS.index('Editor'), True, '', index
    # Keep Patch at its existing host index 0.
    return appended, GROUPS.index(group(parameter)), index != 0, host_name(parameter).casefold(), index
