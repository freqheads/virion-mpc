"""Expand the shared choice option rows with their per-route remaps."""
import copy


def visual_instance_children(node,definitions):
    """Resolve Virion's four-point/ADSR placement bindings for skin assertions."""
    kind=node['componentData']['type']
    children=definitions[kind]['componentsData']
    if not kind.startswith(('NativeCurveCell','SharedADSREnvelope')):return children
    bindings={entry['key']:entry['value'] for entry in node['handle remapping']['map']}
    result=copy.deepcopy(children)
    for child in result:
        area=child['bounds']
        if area.get('boundsType')=='Relative':
            width,height=map(float,node['bounds']['bounds'].split()[2:])
            curve=kind.startswith('NativeCurveCell')
            expected=('0, 0, (parent.width - 1) / 3 * 5 + 1, parent.height' if curve
                      else '0, 0, parent.width, parent.height')
            if area['relativeBounds']!=expected:raise AssertionError('Unexpected shared visual rectangle')
            native_width=(width-1)/3*5+1 if curve else width
            area.pop('relativeBounds');area['boundsType']='Absolute'
            area['bounds']=f'0 0 {native_width:g} {height:g}'
        data=child['componentData']['data']
        for key,value in data.items():
            if key.endswith('Handle') and isinstance(value,str):data[key]=bindings.get(value,value)
        child['componentData']['name']=node['componentData']['name']+(' native envelope' if kind.startswith('NativeCurveCell') else '')
    return result


def choice_panel_children(panel,definitions):
    children=panel['componentsData']
    options=next((node for node in children
                  if node['componentData']['type'].startswith(('ModulationChoiceOptions','SoftKnobChoiceOptions'))),None)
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
