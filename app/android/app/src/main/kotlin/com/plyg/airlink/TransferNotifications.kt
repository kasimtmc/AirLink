package com.plyg.airlink

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.os.Build

/**
 * Files on their way to a paired device: a notification with the progress and İptal, kept up to
 * date by the app (platform::showTransferProgress), and its last word as it ends. İptal is told
 * back through [takeCancelled].
 */
object TransferNotifications {
    private const val CHANNEL = "transfers"
    private const val ACTION_CANCEL = "com.plyg.airlink.CANCEL_TRANSFER"
    private val cancelled = mutableListOf<String>()

    private fun idOf(transfer: String) = 0x7000 + (transfer.hashCode() and 0xfff)

    private fun channel(context: Context, manager: NotificationManager) {
        if (Build.VERSION.SDK_INT < 26 || manager.getNotificationChannel(CHANNEL) != null) return
        manager.createNotificationChannel(
            NotificationChannel(CHANNEL, Texts.tr("Dosya aktarımları"), NotificationManager.IMPORTANCE_LOW).apply { setShowBadge(false) },
        )
    }

    /** percent: 0–100, or -1 while it isn't known; ended: the last word (no progress, no İptal). */
    @JvmStatic
    fun show(transfer: String, title: String, text: String, percent: Int, ended: Boolean) {
        val context = AirLinkService.appContext ?: return
        val manager = context.getSystemService(NotificationManager::class.java) ?: return
        channel(context, manager)
        @Suppress("DEPRECATION")
        val builder = (if (Build.VERSION.SDK_INT >= 26) Notification.Builder(context, CHANNEL) else Notification.Builder(context))
            .setSmallIcon(if (ended) R.drawable.ic_stat_airlink else android.R.drawable.stat_sys_upload)
            .setContentTitle(title)
            .setContentText(text)
            .setOnlyAlertOnce(true)
            .setOngoing(!ended)
            .setAutoCancel(ended)
        if (!ended) {
            builder.setProgress(100, percent.coerceAtLeast(0), percent < 0)
            val cancel = PendingIntent.getBroadcast(
                context, idOf(transfer), Intent(context, TransferCancelReceiver::class.java).setAction(ACTION_CANCEL).putExtra("id", transfer),
                PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
            )
            builder.addAction(Notification.Action.Builder(null, Texts.tr("İptal"), cancel).build())
        }
        try { manager.notify(idOf(transfer), builder.build()) } catch (_: SecurityException) { }
    }

    @JvmStatic
    fun hide(transfer: String) {
        AirLinkService.appContext?.getSystemService(NotificationManager::class.java)?.cancel(idOf(transfer))
    }

    /** The transfers İptal was pressed on, since the last call. */
    @JvmStatic
    fun takeCancelled(): Array<String> = synchronized(cancelled) {
        val list = cancelled.toTypedArray()
        cancelled.clear()
        list
    }

    fun cancel(transfer: String) {
        synchronized(cancelled) { cancelled.add(transfer) }
    }
}

class TransferCancelReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        intent.getStringExtra("id")?.let(TransferNotifications::cancel)
    }
}
