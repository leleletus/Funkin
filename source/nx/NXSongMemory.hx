package nx;

#if switch
import funkin.play.song.Song;

/**
 * Keeps the parsed charts of one song only (INC-55).
 *
 * V-Slice parses a song's charts (every difficulty of every variation) into its Song entry when the song loads and never
 * drops them: the registry keeps every Song for the whole session, so each song played leaves its notes in memory. On PC
 * that is unnoticed; on Switch a long session (FULL_GAME, ~70 charts) kept growing the garbage collector's live memory
 * (215 -> 473 MB). Every load goes through LoadingState, which parses the target song again (cacheCharts(true)), so the
 * previous song's notes are no longer needed then. A restart of the same song keeps them (same Song object).
 */
class NXSongMemory
{
  static var lastSong:Null<Song> = null;

  /**
   * Called by LoadingState right before it parses `song`'s charts.
   */
  public static function beforeCacheCharts(song:Null<Song>):Void
  {
    if (song == null) return;
    if (lastSong != null && lastSong != song) lastSong.clearCharts();
    lastSong = song;
  }
}
#end
