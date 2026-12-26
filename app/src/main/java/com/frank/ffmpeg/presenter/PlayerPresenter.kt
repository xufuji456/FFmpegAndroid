package com.frank.ffmpeg.presenter

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.ScaleGestureDetector
import android.view.View
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.RelativeLayout
import android.widget.SeekBar
import android.widget.SeekBar.OnSeekBarChangeListener
import android.widget.TextView
import androidx.core.view.isVisible
import com.frank.ffmpeg.R
import com.frank.ffmpeg.util.PlayerUtil
import com.frank.ffmpeg.util.TimeUtil
import com.frank.ffmpeg.view.PlayerView
import com.frank.next.player.IPlayer
import com.frank.next.player.TrackInfo
import kotlin.math.max
import kotlin.math.min

/**
 * Note: Presenter of player
 * Date: 2026/1/28 08:08
 * Author: frank
 */
class PlayerPresenter {

    companion object {
        const val TAG = "PlayerPresenter"
    }

    // UI
    private lateinit var backView:          ImageView
    private lateinit var textPosition:      TextView
    private lateinit var textDuration:      TextView
    private lateinit var progressSeekBar:   SeekBar
    private lateinit var switchSpeed:       TextView
    private lateinit var switchSubtitle:    TextView
    private lateinit var subtitleView:      TextView
    private lateinit var switchResolution:  TextView
    private lateinit var playPauseButton:   ImageView
    private lateinit var videoPlayerView:   PlayerView
    private lateinit var videoTopLayout:    RelativeLayout
    private lateinit var videoFrameLayout:  RelativeLayout
    private lateinit var videoBottomLayout: RelativeLayout

    // debug information
    private lateinit var debugInfoLayout:    LinearLayout
    private lateinit var debugInfoNameView:  TextView
    private lateinit var debugContentLayout: View
    private lateinit var debugInfoValueView: TextView

    // scale
    private var scaleFactor    = 1.0f
    private var oldScaleFactor = 1.0f
    private var currentSpeed   = 1.0f

    private lateinit var mContext:  Activity
    private lateinit var mListener: OnPresenterListener

    interface OnPresenterListener {

        fun onNextUrl(): String

    }

    fun initView(view: View, context: Activity) {
        mContext = context

        initDebugInfoView(view)
        initVideoViewScale(view)
        initVideoProgressView(view)
        initVideoControllerView(view)
    }

    fun setOnPresenterListener(listener: OnPresenterListener) {
        mListener = listener
    }

    fun initPlayer(url: String) {
        videoPlayerView.setVideoPath(url)
    }

    fun getPlayerView(): PlayerView {
        return videoPlayerView
    }

    private fun initVideoControllerView(view: View) {
        backView          = view.findViewById(R.id.img_player_back)
        textPosition      = view.findViewById(R.id.tv_player_position)
        textDuration      = view.findViewById(R.id.tv_player_duration)
        videoTopLayout    = view.findViewById(R.id.layout_player_top)
        playPauseButton   = view.findViewById(R.id.img_player_pause)
        switchSpeed       = view.findViewById(R.id.txt_speed)
        switchSubtitle    = view.findViewById(R.id.txt_subtitle_track)
        subtitleView      = view.findViewById(R.id.txt_subtitle)
        switchResolution  = view.findViewById(R.id.txt_video_track)
        videoPlayerView   = view.findViewById(R.id.view_player_controller)
        videoBottomLayout = view.findViewById(R.id.layout_player_bottom)

        backView.setOnClickListener {
            mContext.finish()
        }
        switchSpeed.setOnClickListener {
            showSpeedDialog()
        }
        switchSubtitle.setOnClickListener {
            showSubtitleDialog()
        }
        switchResolution.setOnClickListener {

        }
        playPauseButton.setOnClickListener {
            if (videoPlayerView.isPlaying()) {
                videoPlayerView.pause()
                playPauseButton.setBackgroundResource(R.drawable.ic_play)
            } else {
                videoPlayerView.start()
                playPauseButton.setBackgroundResource(R.drawable.ic_pause)
            }
        }

        registerPlayerListener()
    }

    private fun showSpeedDialog() {
        val speedList = arrayListOf("0.25", "0.5", "1.0", "1.5", "2.0")
        var checkedItem = 2
        for (speed in speedList) {
            if (speed.toFloat() == currentSpeed) {
                checkedItem = speedList.indexOf(speed)
                break
            }
        }

        AlertDialog.Builder(mContext)
            .setTitle(R.string.subtitle_track)
            .setSingleChoiceItems(speedList.toTypedArray(), checkedItem) { dialog, which ->
                val speed = speedList[which].toFloat()
                videoPlayerView.setSpeed(speed)
                currentSpeed = speed
                dialog.dismiss()
            }
            .show()
    }

    private fun showSubtitleDialog() {
        val player = videoPlayerView.getPlayer() ?: return
        val tracks = player.trackList
        val trackIdList = arrayListOf(-1)
        val nameList    = arrayListOf(mContext.getString(R.string.subtitle_off))
        for (trackInfo in tracks) {
            if (trackInfo.trackType == TrackInfo.TRACK_TYPE_SUBTITLE) {
                nameList.add(trackInfo.language)
                trackIdList.add(trackInfo.streamIndex)
            }
        }
        val selectedId = player.getSelectedTrack(TrackInfo.TRACK_TYPE_SUBTITLE)
        val checkedItem = max(0, trackIdList.indexOf(selectedId))

        AlertDialog.Builder(mContext)
            .setTitle(R.string.subtitle_track)
            .setSingleChoiceItems(nameList.toTypedArray(), checkedItem) { dialog, which ->
                val streamIndex = trackIdList[which]
                val ret = if (streamIndex < 0) {
                    player.deselectTrack(selectedId)
                } else {
                    player.selectTrack(streamIndex)
                }
                Log.i(TAG, "switch subtitle to $streamIndex, ret=$ret")
                if (streamIndex < 0) {
                    updateSubtitle("")
                }
                dialog.dismiss()
            }
            .show()
    }

    private fun updateSubtitle(text: String?) {
        if (text.isNullOrEmpty()) {
            subtitleView.text = ""
            subtitleView.visibility = View.GONE
        } else {
            subtitleView.text = text
            subtitleView.visibility = View.VISIBLE
        }
    }

    private fun initVideoProgressView(view: View) {
        progressSeekBar = view.findViewById(R.id.seekbar_player_progress)
        progressSeekBar.setOnSeekBarChangeListener(object : OnSeekBarChangeListener {
            override fun onStartTrackingTouch(p0: SeekBar?) {
            }

            override fun onStopTrackingTouch(seekBar: SeekBar?) {
                videoPlayerView.seekTo(seekBar!!.progress)
            }

            override fun onProgressChanged(
                seekBar: SeekBar?,
                progress: Int,
                fromUser: Boolean
            ) {
                if (!fromUser)
                    return
                progressSeekBar.progress = progress
            }
        })

        val handler = Handler(Looper.getMainLooper())
        val updateSeekBar = object : Runnable {
            override fun run() {
                val position = videoPlayerView.getCurrentPosition()
                if (position > 0) {
                    progressSeekBar.progress = position
                }
                textPosition.text = TimeUtil.getVideoTime(position.toLong())
                videoPlayerView.getPlayer()?.let { updateDebugInfo(it) }
                handler.postDelayed(this, 1000)
            }
        }
        handler.post(updateSeekBar)
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun initVideoViewScale(view: View) {
        videoFrameLayout = view.findViewById(R.id.layout_player_root)
        val scaleGestureDetector = ScaleGestureDetector(
            mContext,
            object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
                override fun onScale(detector: ScaleGestureDetector): Boolean {
                    oldScaleFactor = scaleFactor
                    scaleFactor *= detector.scaleFactor
                    scaleFactor = max(1.0f, min(scaleFactor, 5.0f))
                    videoPlayerView.setViewScale(scaleFactor)
                    return true
                }
            })

        videoFrameLayout.setOnTouchListener { _, event ->
            scaleGestureDetector.onTouchEvent(event)
            true
        }
    }

    private fun initDebugInfoView(view: View) {
        debugInfoLayout    = view.findViewById(R.id.layout_realtime_info)
        debugInfoNameView  = view.findViewById(R.id.tv_info_name)
        debugInfoValueView = view.findViewById(R.id.tv_info_value)
        debugContentLayout = view.findViewById(R.id.layout_player_info)
        debugContentLayout.visibility = View.VISIBLE
        debugContentLayout.setOnClickListener {
            debugInfoLayout.visibility = if (debugInfoLayout.isVisible)
                View.INVISIBLE
            else
                View.VISIBLE
        }
    }

    private fun updateDebugInfo(mediaPlayer: IPlayer) {
        val debugInfo = PlayerUtil.getDebugInfo(mediaPlayer, videoPlayerView.getRenderViewType())
        debugInfoNameView.text  = debugInfo.first
        debugInfoValueView.text = debugInfo.second
    }

    private fun registerPlayerListener() {
        videoPlayerView.setOnPreparedListener { mp ->
            Log.i(TAG, "onPrepared, duration=" + mp.duration)
        }
        videoPlayerView.setOnSubtitleListener { text ->
            updateSubtitle(text)
        }
        videoPlayerView.setOnVideoRenderStartListener { mp ->
            Log.i(TAG, "OnVideoRenderStart...")
            textDuration.text = TimeUtil.getVideoTime(videoPlayerView.getDuration().toLong())
            progressSeekBar.max = videoPlayerView.getDuration()
        }
        videoPlayerView.setOnInfoListener { what, extra ->
            handleVideoInfoEvent(what, extra)
        }
        videoPlayerView.setOnPlayingListener {playing ->
            if (playing) {
                playPauseButton.setBackgroundResource(R.drawable.ic_pause)
            } else {
                playPauseButton.setBackgroundResource(R.drawable.ic_play)
            }
        }
        videoPlayerView.setOnVideoSizeChangedListener { width, height ->
            Log.i(TAG, "onVideoSizeChanged, width=$width, height=$height")
        }
        videoPlayerView.setOnErrorListener { what, extra ->
            run {
                Log.i(TAG, "onError, what=$what, extra=$extra")
                return@run true
            }
        }
        videoPlayerView.setOnSeekCompleteListener {
            Log.i(TAG, "onSeekComplete...")
        }
        videoPlayerView.setOnCompleteListener {
            playPauseButton.setBackgroundResource(R.drawable.ic_play)
            handleVideoPlayCompleteEvent()
        }
    }

    private fun handleVideoPlayCompleteEvent() {
        videoPlayerView.seekTo(0)
        val autoPlayNext = true
        val autoLoop = false
        when {
            autoPlayNext -> {
                val nextUrl = mListener.onNextUrl()
                videoPlayerView.switchVideo(nextUrl)
            }

            autoLoop -> {
                videoPlayerView.start()
            }
        }
    }

    private fun handleVideoInfoEvent(what: Int, extra: Int): Boolean {
        when (what) {
            IPlayer.MSG_OPEN_INPUT -> {

            }
            IPlayer.MSG_FIND_STREAM_INFO -> {

            }
            IPlayer.MSG_VIDEO_FIRST_PACKET -> {

            }
            IPlayer.MSG_VIDEO_DECODE_START -> {

            }
        }
        return true
    }

}
