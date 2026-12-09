import {createRef} from 'react';
import {render, Window} from 'elate/react';
import {ColorPicker} from 'elate/react/color-picker';

// Only the embedded Viewer bundle has this channel. The inspected app runs in a separate host.
const channel = globalThis.__eltMessages;
const picker = createRef();
let sample;

function requestSample() {
  return new Promise((resolve, reject) => {
    if (sample) { reject(new Error('Busy')); return; }
    sample = {resolve, reject};
    channel.post('sample');
  });
}

channel.listen(message => {
  if (message.startsWith('open:')) {
    const [, initialFormat, initialColor, canSample] = message.split(':');
    render(<Window width={255} height={303}>
      <ColorPicker ref={picker} initialColor={initialColor} initialFormat={initialFormat}
        onFormatChange={mode => channel.post('format:' + mode)}
        onPresentation={label => channel.post('label:' + label)}
        requestSample={canSample === '1' ? requestSample : undefined} onPreview={color => channel.post('preview:' + color)}
        onCommit={() => channel.post('apply')} onCancel={() => channel.post('cancel')}/>
    </Window>);
    return true;
  }
  if (message === 'outside') { picker.current?.confirm(); return true; }
  if (!message.startsWith('sample:') && message !== 'unavailable' && message !== 'cancelled') return false;
  const pending = sample;
  sample = undefined;
  if (pending) {
    if (message === 'unavailable') pending.reject(new Error('Unavailable'));
    else pending.resolve(message === 'cancelled' ? null : message.slice(7));
  }
  return true;
});
