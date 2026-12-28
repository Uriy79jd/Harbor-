/** The picture of a kind of weather, by the name that iconOf gives. The widgets use it too, so nothing else may be imported here. */
export function picture(name: string): Resource {
  switch (name) {
    case 'sunny': return $r('app.media.sunny');
    case 'night': return $r('app.media.night');
    case 'partly': return $r('app.media.partly');
    case 'partly_night': return $r('app.media.partly_night');
    case 'fog': return $r('app.media.fog');
    case 'sleet': return $r('app.media.sleet');
    case 'thunder': return $r('app.media.thunder');
    case 'snow': return $r('app.media.snow');
    case 'drizzle': return $r('app.media.drizzle');
    case 'heavy': return $r('app.media.heavy');
    case 'rain': return $r('app.media.rain');
    default: return $r('app.media.cloudy');
  }
}
