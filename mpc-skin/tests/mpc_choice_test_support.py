"""Expand the shared modulation option rows with their per-route remaps."""


def choice_panel_children(panel,definitions):
    children=panel['componentsData']
    options=next((node for node in children
                  if node['componentData']['type'].startswith('ModulationChoiceOptions')),None)
    if options is None:return children
    remap={pair['key']:pair['value'] for pair in options['handle remapping']['map']
           if pair['key']!='Data'}

    def resolve_handles(value):
        if isinstance(value,str):
            prefix,separator,handle=value.rpartition('/')
            return prefix+separator+remap.get(handle,handle)
        if isinstance(value,list):
            return [resolve_handles(item) for item in value]
        if isinstance(value,dict):
            return {key:resolve_handles(item) for key,item in value.items()}
        return value

    body=definitions[options['componentData']['type']]
    position=children.index(options)
    return [*children[:position],*resolve_handles(body['componentsData']),*children[position+1:]]
