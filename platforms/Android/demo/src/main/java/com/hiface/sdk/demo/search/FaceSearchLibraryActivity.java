package com.hiface.sdk.demo.search;

import android.net.Uri;
import android.os.Bundle;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.TextView;
import android.widget.Toast;
import androidx.activity.OnBackPressedCallback;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.PickVisualMediaRequest;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.app.AppCompatActivity;
import androidx.appcompat.widget.PopupMenu;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import com.google.android.material.textfield.TextInputLayout;
import com.hiface.sdk.HiFaceSdk;
import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.search.FaceSearchStore.Person;
import com.hiface.sdk.demo.ui.DemoWindowInsets;
import java.util.Collections;
import java.util.List;

/**
 * Face-library management example with paging, exact lookup, bulk import, and deletion; Store
 * serializes database operations.
 *
 * 人脸库管理示例：滚动加载、精确查询、批量导入和删除；数据库操作由 Store 串行执行。
 */
public final class FaceSearchLibraryActivity extends AppCompatActivity {
    private static final int LOAD_SIZE = 100;
    private static final int PREFETCH_REMAINING = 10;

    private FaceSearchStore store;
    private FaceSearchStore.Request<?> pendingTask;
    private RecyclerView rows;
    private LinearLayoutManager layoutManager;
    private FaceSearchLibraryAdapter adapter;
    private TextView status;
    private EditText query;
    private View empty;
    private TextView emptyTitle;
    private TextView emptyHint;
    private View menuButton;
    private TextInputLayout queryField;
    private AlertDialog dialog;
    // Database and list-diff callbacks may update only the foreground query that started them.
    // A refresh, a new query, or cancellation invalidates older page and import callbacks.
    private int generation;
    private int nextOffset;
    private long total;
    private boolean canLoadMore;
    private boolean lookupMode;
    private boolean loading;
    private boolean importing;
    private boolean stoppingImport;
    private boolean exitAfterImport;
    // The stopped import still owns its final batch. Reopen the library after its completion callback.
    private boolean importCleanupPending;
    private boolean pageStarted;
    private int importSaved;
    private final ActivityResultLauncher<PickVisualMediaRequest> photos = registerForActivityResult(
            new ActivityResultContracts.PickMultipleVisualMedia(FaceSearchStore.LOCAL_PHOTO_LIMIT), uris -> {
                if (uris.isEmpty() || !pageStarted || importing) return;
                // Some document pickers do not enforce the requested limit.
                if (uris.size() > FaceSearchStore.LOCAL_PHOTO_LIMIT) {
                    Toast.makeText(this, R.string.search_ui_photo_limit, Toast.LENGTH_LONG).show();
                    return;
                }
                confirmPhotoImport(uris);
            });

    /**
     * Create a screen-owned connection and list; start reads when the screen becomes visible.
     *
     * 创建页面独享的数据库连接和列表，实际读取在页面可见时触发。
     */
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.activity_face_search_library);
        DemoWindowInsets.applyToContent(this);
        bindViews();
        bindActions();
    }

    /**
     * Bind list and empty-state controls; the screen confirms deletion before executing it.
     *
     * 绑定列表和空态控件，删除操作交回页面确认后执行。
     */
    private void bindViews() {
        rows = findViewById(R.id.libraryRows);
        status = findViewById(R.id.libraryStatus);
        query = findViewById(R.id.libraryQuery);
        empty = findViewById(R.id.libraryEmpty);
        emptyTitle = findViewById(R.id.libraryEmptyTitle);
        emptyHint = findViewById(R.id.libraryEmptyHint);
        menuButton = findViewById(R.id.libraryMenu);
        queryField = findViewById(R.id.libraryQueryField);

        layoutManager = new LinearLayoutManager(this);
        rows.setLayoutManager(layoutManager);
        rows.setHasFixedSize(true);
        rows.setItemAnimator(null);
        adapter = new FaceSearchLibraryAdapter(this::confirmDelete, this::editMetadata);
        rows.setAdapter(adapter);
    }

    /**
     * Bind the menu, exact-ID lookup, and prefetching when ten items remain before the list end.
     *
     * 绑定功能菜单、精确 ID 查询和距列表末尾 10 条时的下一批预加载。
     */
    private void bindActions() {
        findViewById(R.id.libraryBack).setOnClickListener(v -> requestExit());
        getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
            @Override
            public void handleOnBackPressed() {
                requestExit();
            }
        });
        menuButton.setOnClickListener(this::showMenu);
        queryField.setEndIconOnClickListener(v -> lookup());
        query.setOnEditorActionListener((v, action, event) -> {
            if (action == EditorInfo.IME_ACTION_SEARCH) {
                lookup();
                return true;
            }
            return false;
        });
        query.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
                if (s.toString().trim().isEmpty() && lookupMode) {
                    loadFirstPage();
                }
            }

            @Override
            public void afterTextChanged(Editable value) {
            }
        });
        rows.addOnScrollListener(new RecyclerView.OnScrollListener() {
            @Override
            public void onScrolled(@NonNull RecyclerView view, int dx, int dy) {
                if (dy > 0) {
                    loadMoreIfNeeded();
                }
            }
        });
    }

    /** Keep both sample imports and local photos in the same menu. */
    private void showMenu(View anchor) {
        PopupMenu popup = new PopupMenu(this, anchor);
        popup.inflate(R.menu.face_search_library);
        popup.setOnMenuItemClickListener(item -> {
            if (item.getItemId() == R.id.libraryMenuImportPhoto) {
                photos.launch(new PickVisualMediaRequest.Builder()
                        .setMediaType(ActivityResultContracts.PickVisualMedia.ImageOnly.INSTANCE).build());
                return true;
            }
            if (item.getItemId() == R.id.libraryMenuImportFeatures) {
                confirmImport(false);
                return true;
            }
            if (item.getItemId() == R.id.libraryMenuImportImages) {
                confirmImport(true);
                return true;
            }
            return false;
        });
        popup.show();
    }

    /**
     * saveFeatures inserts or replaces records; explain counts, replacement behavior, and network
     * requirements before import.
     *
     * 导入通过 saveFeatures 新增或覆盖，开始前明确说明数量、覆盖行为及图片网络要求。
     */
    private void confirmImport(boolean images) {
        if (loading) {
            return;
        }
        if (dialog != null) {
            dialog.dismiss();
        }
        dialog = SearchUi.dialog(this)
                .setTitle(images ? R.string.search_ui_import_images
                        : R.string.search_ui_import_features)
                .setMessage(images ? R.string.search_ui_import_images_message
                        : R.string.search_ui_import_features_message)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.search_ui_import_start,
                        (d, which) -> startImport(images, Collections.emptyList(), ""))
                .create();
        dialog.show();
    }

    private void confirmPhotoImport(List<Uri> photos) {
        EditText folder = new EditText(this);
        folder.setSingleLine(true);
        folder.setHint(R.string.search_ui_photo_folder);
        android.widget.FrameLayout fields = new android.widget.FrameLayout(this);
        int padding = (int) (20 * getResources().getDisplayMetrics().density);
        fields.setPadding(padding, 0, padding, 0);
        fields.addView(folder);
        if (dialog != null) dialog.dismiss();
        dialog = SearchUi.dialog(this)
                .setTitle(R.string.search_ui_import_photo)
                .setMessage(R.string.search_ui_photo_id_rule)
                .setView(fields)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.search_ui_import_start, (d, which) -> {
                    if (!pageStarted || importing || store == null) return;
                    cancelTask(); // Returning from the picker can start a list refresh.
                    startImport(true, photos, folder.getText().toString());
                }).create();
        dialog.show();
    }

    /**
     * The screen selects only the import type; Store serializes JSON parsing, download, extraction, and
     * batched writes.
     *
     * 页面只选择导入类型；JSON 解析、下载、特征提取和分批写库都由 Store 串行完成。
     */
    private void startImport(boolean images, List<Uri> local, String folder) {
        if (store == null || (loading && local.isEmpty())) {
            return;
        }
        int requestId = ++generation;
        int count = !local.isEmpty() ? local.size() : images ? FaceSearchStore.IMAGE_DEMO_COUNT
                : FaceSearchStore.FEATURE_DEMO_COUNT;
        loading = true;
        importing = true;
        stoppingImport = false;
        exitAfterImport = false;
        importSaved = 0;
        // Bind the image-import SDK to this screen and close it explicitly during import cleanup.
        //
        // 批量图片导入的临时 SDK 绑定当前页面生命周期，并在导入清理时显式关闭。
        final HiFaceSdk ownedSdk = images ? HiFaceSdk.builder(this).lifecycleOwner(this).build() : null;
        status.setText(getString(R.string.search_ui_import_progress, 0, count, 0));
        updateActions();
        FaceSearchStore.ProgressCallback progress = value -> {
            if (requestId == generation) {
                importSaved = value.imported;
                status.setText(getString(R.string.search_ui_import_progress,
                        value.processed, value.total, value.imported));
            }
        };
        FaceSearchStore.Callback<FaceSearchStore.ImportSummary> complete = result -> {
            if (ownedSdk != null) {
                ownedSdk.close();
            }
            if (requestId != generation) {
                if (importCleanupPending) {
                    importCleanupPending = false;
                    if (dialog != null) {
                        dialog.dismiss();
                    }
                    if (pageStarted) {
                        if (result.isSuccess()) {
                            FaceSearchStore.ImportSummary summary = result.requireValue();
                            Toast.makeText(this, getString(R.string.search_ui_import_stopped,
                                    summary.imported, summary.failed), Toast.LENGTH_LONG).show();
                        }
                        openAndLoad();
                    }
                }
                return;
            }
            if (pendingTask != null) {
                importSaved = pendingTask.savedCount();
            }
            pendingTask = null;
            loading = false;
            importing = false;
            stoppingImport = false;
            if (dialog != null) {
                dialog.dismiss();
            }
            if (result.isFailure()) {
                showError(result.requireError(), false);
                status.setText(getString(R.string.search_ui_import_failed_saved, importSaved)
                        + "\n" + getString(SearchUi.errorText(result.requireError())));
                exitAfterImport = false;
                return;
            }
            FaceSearchStore.ImportSummary summary = result.requireValue();
            String message = getString(
                    summary.stopped ? R.string.search_ui_import_stopped : R.string.search_ui_import_done,
                    summary.imported, summary.failed);
            if (summary.blurry > 0) message += "\n" + getString(R.string.capture_import_blurry, summary.blurry);
            if (exitAfterImport) {
                dialog = SearchUi.dialog(this).setTitle(R.string.search_ui_import_saved_title)
                        .setMessage(message).setCancelable(false)
                        .setPositiveButton(R.string.cd_back, (d, which) -> finish()).create();
                dialog.show();
                return;
            }
            Toast.makeText(this, message, Toast.LENGTH_LONG).show();
            if (summary.singlePhotoId != null) {
                query.setText(summary.singlePhotoId);
                lookup();
            } else {
                resetSearch();
            }
        };
        if (!local.isEmpty()) {
            pendingTask = store.importPhotos(local, folder, ownedSdk.capture(), progress, complete);
        } else if (images) {
            pendingTask = store.importImageDemo(ownedSdk.capture(), progress, complete);
        } else {
            pendingTask = store.importFeatureDemo(progress, complete);
        }
    }

    /**
     * Clear exact lookup and trigger only one initial-page read.
     *
     * 清除精确查询并只触发一次首批读取。
     */
    private void resetSearch() {
        lookupMode = false;
        query.setText("");
        loadFirstPage();
    }

    /**
     * Clear the old list and reload the first 100 records.
     *
     * 清空旧列表并从前 100 条重新读取。
     */
    private void loadFirstPage() {
        if (store == null) {
            return;
        }
        cancelTask();
        generation++;
        lookupMode = false;
        loading = false;
        total = 0;
        nextOffset = 0;
        canLoadMore = false;
        adapter.submitList(Collections.emptyList());
        rows.scrollToPosition(0);
        loadPage(0);
    }

    /**
     * Prefetch the next 100 records when item 90, 190, 290, and so on becomes visible.
     *
     * 第 90、190、290…条进入可见范围时，提前读取下一批 100 条。
     */
    private void loadMoreIfNeeded() {
        if (loading || lookupMode || adapter.getItemCount() == 0 || !canLoadMore) {
            return;
        }
        int lastVisible = layoutManager.findLastVisibleItemPosition();
        if (lastVisible >= adapter.getItemCount() - PREFETCH_REMAINING - 1) {
            loadPage(nextOffset);
        }
    }

    /**
     * Read a batch at the requested database offset; replace the first page and merge later pages by ID.
     *
     * 从指定数据库偏移读取一批；首次替换列表，后续按 ID 合并。
     */
    private void loadPage(int start) {
        int requestId = generation;
        showLoading(start == 0);
        pendingTask = store.loadPage(start, LOAD_SIZE, result -> {
            if (requestId != generation) {
                return;
            }
            pendingTask = null;
            if (result.isFailure()) {
                showError(result.requireError(), start == 0);
                return;
            }
            showPage(requestId, start, result.requireValue());
        });
    }

    /**
     * Merge the Adapter's committed snapshot instead of keeping a second list; wait for Diff completion
     * before paging again.
     *
     * 合并 Adapter 已提交的快照，不再维护第二份列表；Diff 完成后才允许继续翻页。
     */
    private void showPage(int requestId, int start, FaceSearchStore.Page loaded) {
        List<Person> merged = start == 0 ? loaded.people
                : FaceSearchStore.mergePeople(adapter.getCurrentList(), loaded.people);
        adapter.submitList(merged, () -> {
            if (requestId != generation) {
                return;
            }
            loading = false;
            nextOffset = start + loaded.people.size();
            canLoadMore = !loaded.people.isEmpty() && nextOffset < loaded.total;
            total = start > 0 && loaded.people.isEmpty()
                    ? merged.size() : Math.max(loaded.total, merged.size());
            empty.setVisibility(View.GONE);
            status.setText(getString(R.string.search_ui_total, total));
            if (total == 0) {
                showEmpty(R.string.search_ui_empty_library, R.string.search_ui_empty_library_hint);
            }
            updateActions();
            loadMoreIfNeeded();
        });
    }

    /**
     * Look up the full faceId exactly; empty input returns to paging, and NOT_FOUND displays an empty
     * result.
     *
     * 按完整 faceId 精确查询；空输入返回滚动列表，NOT_FOUND 显示空结果。
     */
    private void lookup() {
        if (loading || store == null) {
            return;
        }
        String faceId = query.getText().toString().trim();
        if (faceId.isEmpty()) {
            loadFirstPage();
            return;
        }
        InputMethodManager keyboard = (InputMethodManager) getSystemService(INPUT_METHOD_SERVICE);
        if (keyboard != null) {
            keyboard.hideSoftInputFromWindow(query.getWindowToken(), 0);
        }
        cancelTask();
        int requestId = ++generation;
        lookupMode = true;
        showLoading(true);
        pendingTask = store.find(faceId, result -> {
            if (requestId != generation) {
                return;
            }
            pendingTask = null;
            if (result.isFailure() && result.requireError().getCode() != HiFaceErrorCode.NOT_FOUND) {
                showError(result.requireError(), true);
                return;
            }
            List<Person> found = result.isSuccess()
                    ? Collections.singletonList(result.requireValue()) : Collections.emptyList();
            showLookup(requestId, found);
        });
    }

    /**
     * Submit the single-ID lookup result; use a dedicated not-found message for missing records.
     *
     * 提交单条 ID 查询结果，缺失记录使用专门的未找到提示。
     */
    private void showLookup(int requestId, List<Person> found) {
        adapter.submitList(found, () -> {
            if (requestId != generation) {
                return;
            }
            loading = false;
            nextOffset = 0;
            canLoadMore = false;
            rows.scrollToPosition(0);
            empty.setVisibility(View.GONE);
            status.setText(R.string.search_ui_lookup_result);
            if (found.isEmpty()) {
                showEmpty(R.string.search_ui_not_found, R.string.search_ui_not_found_hint);
            }
            updateActions();
        });
    }


    /**
     * Update metadata through the database without creating an inference SDK.
     *
     * 通过数据库修改资料，不创建推理 SDK。
     */
    private void editMetadata(Person person) {
        if (loading || store == null) {
            return;
        }
        android.widget.LinearLayout fields = new android.widget.LinearLayout(this);
        fields.setOrientation(android.widget.LinearLayout.VERTICAL);
        int padding = (int) (20 * getResources().getDisplayMetrics().density);
        fields.setPadding(padding, padding, padding, 0);
        EditText group = new EditText(this), tag = new EditText(this);
        group.setHint(R.string.search_metadata_group);
        tag.setHint(R.string.search_metadata_tag);
        group.setSingleLine(true);
        tag.setSingleLine(true);
        group.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(256)});
        tag.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(256)});
        group.setText(person.group);
        tag.setText(person.tag);
        TextView groupLabel = new TextView(this), tagLabel = new TextView(this);
        groupLabel.setText(R.string.search_metadata_group);
        tagLabel.setText(R.string.search_metadata_tag);
        fields.addView(groupLabel);
        fields.addView(group);
        fields.addView(tagLabel);
        fields.addView(tag);
        if (dialog != null) {
            dialog.dismiss();
        }
        dialog = SearchUi.dialog(this).setTitle(R.string.search_metadata_edit)
                .setMessage(person.id).setView(fields)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.search_metadata_save, (d, which) ->
                        saveMetadata(person.id, group.getText().toString(), tag.getText().toString())).create();
        dialog.show();
    }

    private void saveMetadata(String id, String group, String tag) {
        if (store == null || loading) {
            return;
        }
        int requestId = ++generation;
        showLoading(false);
        pendingTask = store.updateMetadata(id, group, tag, result -> onEntryChanged(requestId, result));
    }

    /**
     * Show the exact ID to be deleted and submit deletion only after user confirmation.
     *
     * 显示待删除的具体 ID，用户确认后才提交删除操作。
     */
    private void confirmDelete(String faceId) {
        if (loading) {
            return;
        }
        if (dialog != null) {
            dialog.dismiss();
        }
        AlertDialog confirmation = SearchUi.dialog(this)
                .setTitle(R.string.search_ui_delete_title)
                .setMessage(getString(R.string.search_ui_delete_message, faceId))
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.search_ui_delete_confirm, (d, which) -> delete(faceId))
                .create();
        confirmation.setOnShowListener(d -> confirmation.getButton(AlertDialog.BUTTON_POSITIVE)
                .setTextColor(getColor(R.color.search_error_color)));
        dialog = confirmation;
        confirmation.show();
    }

    /**
     * Delete the ID serially, then refresh the current lookup or reload the first page.
     *
     * 串行删除指定 ID，成功后刷新当前查询或从首批重新加载。
     */
    private void delete(String faceId) {
        if (store == null || loading) {
            return;
        }
        int requestId = ++generation;
        showLoading(false);
        pendingTask = store.delete(faceId, result -> onEntryChanged(requestId, result));
    }

    /** Both edits and deletions refresh the view the user was browsing when the write began. */
    private void onEntryChanged(int requestId, HiFaceResult<Boolean> result) {
        if (requestId != generation) {
            return;
        }
        pendingTask = null;
        loading = false;
        if (result.isFailure()) {
            showError(result.requireError(), adapter.getItemCount() == 0);
        } else if (lookupMode) {
            lookup();
        } else {
            loadFirstPage();
        }
    }

    /**
     * Show loading for the first read; retain the current count during append reads to avoid flicker while
     * scrolling.
     *
     * 首次读取显示加载提示；追加读取保留当前条数，避免列表滚动时文案闪烁。
     */
    private void showLoading(boolean initial) {
        loading = true;
        if (initial) {
            status.setText(R.string.search_ui_loading);
        }
        updateActions();
    }

    /**
     * Invalidate unfinished screen tasks and callbacks without undoing committed database batches.
     *
     * 使未完成页面任务及其回调失效；已经提交的数据库批次保持有效。
     */
    private void cancelTask() {
        if (pendingTask != null) {
            pendingTask.cancel();
            pendingTask = null;
        }
    }

    private void requestExit() {
        if (importCleanupPending || (importing && stoppingImport)) {
            if (dialog != null && dialog.isShowing()) {
                return;
            }
            dialog = SearchUi.dialog(this).setTitle(R.string.search_ui_import_running_title)
                    .setMessage(R.string.search_ui_import_stopping)
                    .setPositiveButton(android.R.string.ok, null).create();
            dialog.show();
            return;
        }
        if (!importing) {
            finish();
            return;
        }
        if (dialog != null && dialog.isShowing()) {
            return;
        }
        dialog = SearchUi.dialog(this).setTitle(R.string.search_ui_import_running_title)
                .setMessage(R.string.search_ui_import_exit_message)
                .setNegativeButton(R.string.search_ui_import_continue, null)
                .setPositiveButton(R.string.search_ui_import_stop_exit, (d, which) -> {
                    if (!importing) {
                        finish();
                        return;
                    }
                    exitAfterImport = true;
                    stoppingImport = true;
                    status.setText(R.string.search_ui_import_stopping);
                    if (pendingTask != null) {
                        pendingTask.stop();
                    }
                }).create();
        dialog.show();
    }

    /**
     * Enable lookup and menu actions only while no database task is running.
     *
     * 查询和功能菜单只在没有数据库任务运行时可用。
     */
    private void updateActions() {
        menuButton.setEnabled(!loading);
        queryField.setEnabled(!loading);
    }

    /**
     * Show empty-list guidance that distinguishes an empty database, a missing ID, and a read failure.
     *
     * 显示空列表的标题与引导，区分空库、未找到和读取失败。
     */
    private void showEmpty(@StringRes int title, @StringRes int hint) {
        empty.setVisibility(View.VISIBLE);
        emptyTitle.setText(title);
        emptyHint.setText(hint);
    }

    /** Keep loaded rows on an append failure. The search action retries the current query. */
    private void showError(HiFaceError error, boolean initial) {
        loading = false;
        canLoadMore = false;
        status.setText(SearchUi.errorText(error));
        if (initial) {
            nextOffset = 0;
            adapter.submitList(Collections.emptyList());
            showEmpty(R.string.search_ui_library_error, R.string.search_ui_library_error_hint);
        }
        updateActions();
    }

    /**
     * Reload the first page on return to show database changes from other screens.
     *
     * 返回页面时从首批重新读取，展示其他页面产生的数据库变化。
     */
    @Override
    protected void onStart() {
        super.onStart();
        pageStarted = true;
        if (importCleanupPending) {
            loading = true;
            status.setText(R.string.search_ui_import_stopping);
            updateActions();
            return;
        }
        openAndLoad();
    }

    private void openAndLoad() {
        if (store == null) {
            store = new FaceSearchStore(this);
        }
        loading = false;
        lookup();
    }

    /**
     * Stop new input in the background, release resources after the final save batch, and reread saved
     * data on return.
     *
     * 后台停止新输入，尾批保存结束后释放资源，返回时重读已保存的数据。
     */
    @Override
    protected void onStop() {
        generation++;
        pageStarted = false;
        if (importing && pendingTask != null) {
            importCleanupPending = true;
            pendingTask.stop();
            pendingTask = null;
        } else {
            cancelTask();
        }
        if (store != null) {
            store.close();
        }
        store = null;
        if (dialog != null) {
            dialog.dismiss();
            dialog = null;
        }
        loading = false;
        importing = false;
        stoppingImport = false;
        exitAfterImport = false;
        canLoadMore = false;
        // The next onStart queries again; do not retain list data or screen closures from asynchronous Diff
        // work in the background.
        //
        // 下一次 onStart 会重新查询；后台不保留列表数据和异步 Diff 的页面闭包。
        adapter.submitList(null);
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        rows.clearOnScrollListeners();
        rows.setAdapter(null);
        adapter.release();
        super.onDestroy();
    }

}
